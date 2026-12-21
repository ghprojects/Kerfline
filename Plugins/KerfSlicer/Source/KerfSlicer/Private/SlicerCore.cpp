// Kerf Slicer - SlicerCore: preparation, analysis, skinning, hulls, triangulation, loop building.
// Port of js/slicer-core.js. The slicing entry point lives in SlicerSlice.cpp.
#include "SlicerCore.h"
#include "Algo/Sort.h"

namespace Kf
{
	// =============================================================== affine helpers
	FAff FAff::Mul(const FAff& A, const FAff& B)
	{
		FAff R;
		for (int32 C = 0; C < 3; ++C)
		{
			for (int32 Row = 0; Row < 3; ++Row)
			{
				R.M[C * 3 + Row] = A.M[0 * 3 + Row] * B.M[C * 3 + 0] + A.M[1 * 3 + Row] * B.M[C * 3 + 1] + A.M[2 * 3 + Row] * B.M[C * 3 + 2];
			}
		}
		for (int32 Row = 0; Row < 3; ++Row)
		{
			R.M[9 + Row] = A.M[0 * 3 + Row] * B.M[9] + A.M[1 * 3 + Row] * B.M[10] + A.M[2 * 3 + Row] * B.M[11] + A.M[9 + Row];
		}
		return R;
	}

	FAff FAff::FromRT(const FQuat4d& Q, const FVector3d& T)
	{
		// Same rotation as FQuat::RotateVector.
		const double X = Q.X, Y = Q.Y, Z = Q.Z, W = Q.W;
		FAff R;
		R.M[0] = 1 - 2 * (Y * Y + Z * Z); R.M[1] = 2 * (X * Y + W * Z);     R.M[2] = 2 * (X * Z - W * Y);
		R.M[3] = 2 * (X * Y - W * Z);     R.M[4] = 1 - 2 * (X * X + Z * Z); R.M[5] = 2 * (Y * Z + W * X);
		R.M[6] = 2 * (X * Z + W * Y);     R.M[7] = 2 * (Y * Z - W * X);     R.M[8] = 1 - 2 * (X * X + Y * Y);
		R.M[9] = T.X; R.M[10] = T.Y; R.M[11] = T.Z;
		return R;
	}

	bool FAff::Invert(FAff& Out) const
	{
		const double a00 = M[0], a10 = M[1], a20 = M[2], a01 = M[3], a11 = M[4], a21 = M[5], a02 = M[6], a12 = M[7], a22 = M[8];
		const double c00 = a11 * a22 - a12 * a21, c01 = a12 * a20 - a10 * a22, c02 = a10 * a21 - a11 * a20;
		const double Det = a00 * c00 + a01 * c01 + a02 * c02;
		if (!(FMath::Abs(Det) > 1e-6)) return false;
		const double Id = 1.0 / Det;
		const double i00 = c00 * Id, i01 = (a02 * a21 - a01 * a22) * Id, i02 = (a01 * a12 - a02 * a11) * Id;
		const double i10 = c01 * Id, i11 = (a00 * a22 - a02 * a20) * Id, i12 = (a02 * a10 - a00 * a12) * Id;
		const double i20 = c02 * Id, i21 = (a01 * a20 - a00 * a21) * Id, i22 = (a00 * a11 - a01 * a10) * Id;
		Out.M[0] = i00; Out.M[1] = i10; Out.M[2] = i20;
		Out.M[3] = i01; Out.M[4] = i11; Out.M[5] = i21;
		Out.M[6] = i02; Out.M[7] = i12; Out.M[8] = i22;
		const double Tx = M[9], Ty = M[10], Tz = M[11];
		Out.M[9] = -(i00 * Tx + i01 * Ty + i02 * Tz);
		Out.M[10] = -(i10 * Tx + i11 * Ty + i12 * Tz);
		Out.M[11] = -(i20 * Tx + i21 * Ty + i22 * Tz);
		return true;
	}

	// ============================================================ basic geometry
	FBounds ComputeBounds(const TArray<float>& Pos)
	{
		FBounds B;
		const int32 N = Pos.Num() / 3;
		if (N == 0) return B;
		FVector3d Lo(TNumericLimits<double>::Max()), Hi(-TNumericLimits<double>::Max());
		for (int32 I = 0; I < N; ++I)
		{
			const FVector3d P(Pos[3 * I], Pos[3 * I + 1], Pos[3 * I + 2]);
			Lo = FVector3d::Min(Lo, P);
			Hi = FVector3d::Max(Hi, P);
		}
		B.Min = Lo; B.Max = Hi; B.Diag = (Hi - Lo).Length();
		return B;
	}

	static FVector3d AnyPerpendicular(const FVector3d& N)
	{
		FVector3d A = FMath::Abs(N.X) < 0.9 ? FVector3d(1, 0, 0) : FVector3d(0, 1, 0);
		FVector3d U = A - N * FVector3d::DotProduct(A, N);
		const double L = U.Length();
		return L > 0 ? U / L : FVector3d(1, 0, 0);
	}

	void ComputeVertexNormals(FSlMesh& Mesh)
	{
		const TArray<float>& P = Mesh.A[A_Pos];
		const int32 N = Mesh.VertexCount;
		TArray<double> Acc; Acc.SetNumZeroed(N * 3);
		for (int32 T = 0; T + 2 < Mesh.Indices.Num(); T += 3)
		{
			const int32 a = Mesh.Indices[T] * 3, b = Mesh.Indices[T + 1] * 3, c = Mesh.Indices[T + 2] * 3;
			const double e1x = P[b] - P[a], e1y = P[b + 1] - P[a + 1], e1z = P[b + 2] - P[a + 2];
			const double e2x = P[c] - P[a], e2y = P[c + 1] - P[a + 1], e2z = P[c + 2] - P[a + 2];
			const double fx = e1y * e2z - e1z * e2y, fy = e1z * e2x - e1x * e2z, fz = e1x * e2y - e1y * e2x;
			for (int32 V : { a, b, c }) { Acc[V] += fx; Acc[V + 1] += fy; Acc[V + 2] += fz; }
		}
		TArray<float>& Out = Mesh.A[A_Nrm];
		Out.SetNumZeroed(N * 3);
		for (int32 I = 0; I < N; ++I)
		{
			const double X = Acc[3 * I], Y = Acc[3 * I + 1], Z = Acc[3 * I + 2];
			const double L = FMath::Sqrt(X * X + Y * Y + Z * Z);
			if (L > 1e-30) { Out[3 * I] = X / L; Out[3 * I + 1] = Y / L; Out[3 * I + 2] = Z / L; }
			else Out[3 * I + 2] = 1;
		}
	}

	void ComputeTangents(FSlMesh& Mesh)
	{
		const TArray<float>& P = Mesh.A[A_Pos];
		const TArray<float>& Nr = Mesh.A[A_Nrm];
		const TArray<float>& UV = Mesh.A[A_UV];
		const int32 N = Mesh.VertexCount;
		TArray<double> Tan, Bit; Tan.SetNumZeroed(N * 3); Bit.SetNumZeroed(N * 3);
		for (int32 T = 0; T + 2 < Mesh.Indices.Num(); T += 3)
		{
			const int32 i0 = Mesh.Indices[T], i1 = Mesh.Indices[T + 1], i2 = Mesh.Indices[T + 2];
			const double e1x = P[3 * i1] - P[3 * i0], e1y = P[3 * i1 + 1] - P[3 * i0 + 1], e1z = P[3 * i1 + 2] - P[3 * i0 + 2];
			const double e2x = P[3 * i2] - P[3 * i0], e2y = P[3 * i2 + 1] - P[3 * i0 + 1], e2z = P[3 * i2 + 2] - P[3 * i0 + 2];
			const double du1 = UV[2 * i1] - UV[2 * i0], dv1 = UV[2 * i1 + 1] - UV[2 * i0 + 1];
			const double du2 = UV[2 * i2] - UV[2 * i0], dv2 = UV[2 * i2 + 1] - UV[2 * i0 + 1];
			const double R = du1 * dv2 - du2 * dv1;
			if (FMath::Abs(R) < 1e-20) continue;
			const double F = 1.0 / R;
			const double tx = (e1x * dv2 - e2x * dv1) * F, ty = (e1y * dv2 - e2y * dv1) * F, tz = (e1z * dv2 - e2z * dv1) * F;
			const double bx = (e2x * du1 - e1x * du2) * F, by = (e2y * du1 - e1y * du2) * F, bz = (e2z * du1 - e1z * du2) * F;
			for (int32 V : { i0, i1, i2 })
			{
				Tan[3 * V] += tx; Tan[3 * V + 1] += ty; Tan[3 * V + 2] += tz;
				Bit[3 * V] += bx; Bit[3 * V + 1] += by; Bit[3 * V + 2] += bz;
			}
		}
		TArray<float>& Out = Mesh.A[A_Tan];
		Out.SetNumZeroed(N * 4);
		for (int32 V = 0; V < N; ++V)
		{
			const FVector3d Nv(Nr[3 * V], Nr[3 * V + 1], Nr[3 * V + 2]);
			FVector3d Tv(Tan[3 * V], Tan[3 * V + 1], Tan[3 * V + 2]);
			Tv -= Nv * FVector3d::DotProduct(Tv, Nv);
			double L = Tv.Length();
			if (L < 1e-12) { Tv = AnyPerpendicular(Nv); L = 1; }
			Tv /= L;
			const FVector3d Cr = FVector3d::CrossProduct(Nv, Tv);
			const double W = FVector3d::DotProduct(Cr, FVector3d(Bit[3 * V], Bit[3 * V + 1], Bit[3 * V + 2])) < 0 ? -1 : 1;
			Out[4 * V] = Tv.X; Out[4 * V + 1] = Tv.Y; Out[4 * V + 2] = Tv.Z; Out[4 * V + 3] = W;
		}
	}

	void FillDefaults(FSlMesh& Mesh)
	{
		const int32 N = Mesh.VertexCount;
		if (Mesh.A[A_Nrm].Num() != N * 3) ComputeVertexNormals(Mesh);
		if (Mesh.A[A_UV].Num() != N * 2) Mesh.A[A_UV].SetNumZeroed(N * 2);
		if (Mesh.A[A_Tan].Num() != N * 4) ComputeTangents(Mesh);
		if (Mesh.A[A_Col].Num() != N * 4) { Mesh.A[A_Col].Init(1.f, N * 4); }
		if (Mesh.A[A_Orco].Num() != N * 3) Mesh.A[A_Orco] = Mesh.A[A_Pos];
		if (Mesh.TriMaterial.Num() != Mesh.TriCount()) Mesh.TriMaterial.SetNumZeroed(Mesh.TriCount());
	}

	// =================================================================== welding
	static int32 CellHash(int64 X, int64 Y, int64 Z) { return (int32)((X * 73856093) ^ (Y * 19349663) ^ (Z * 83492791)); }

	static void WeldPositions(const TArray<float>& Pos, double Tol, TArray<int32>& WeldId, TArray<int32>& Rep)
	{
		const int32 N = Pos.Num() / 3;
		WeldId.SetNumUninitialized(N);
		Rep.Reset();
		const double Inv = 1.0 / Tol, Tol2 = Tol * Tol;
		TMap<int32, TArray<int32>> Grid;
		for (int32 V = 0; V < N; ++V)
		{
			const double X = Pos[3 * V], Y = Pos[3 * V + 1], Z = Pos[3 * V + 2];
			const int64 Cx = FMath::FloorToInt64(X * Inv), Cy = FMath::FloorToInt64(Y * Inv), Cz = FMath::FloorToInt64(Z * Inv);
			int32 Found = -1;
			for (int32 Dx = -1; Dx <= 1 && Found < 0; ++Dx)
				for (int32 Dy = -1; Dy <= 1 && Found < 0; ++Dy)
					for (int32 Dz = -1; Dz <= 1 && Found < 0; ++Dz)
					{
						const TArray<int32>* L = Grid.Find(CellHash(Cx + Dx, Cy + Dy, Cz + Dz));
						if (!L) continue;
						for (int32 W : *L)
						{
							const int32 R = Rep[W] * 3;
							const double Ex = Pos[R] - X, Ey = Pos[R + 1] - Y, Ez = Pos[R + 2] - Z;
							if (Ex * Ex + Ey * Ey + Ez * Ez <= Tol2) { Found = W; break; }
						}
					}
			if (Found < 0)
			{
				Found = Rep.Add(V);
				Grid.FindOrAdd(CellHash(Cx, Cy, Cz)).Add(Found);
			}
			WeldId[V] = Found;
		}
	}

	// ======================================================= spatial triangle clusters
	static void BuildClusters(const TArray<float>& Pos, const TArray<uint32>& Idx, int32 MaxPer, FMeshCache& C)
	{
		const int32 M = Idx.Num() / 3;
		TArray<float> Cen; Cen.SetNumUninitialized(M * 3);
		for (int32 T = 0; T < M; ++T)
		{
			const int32 a = Idx[3 * T] * 3, b = Idx[3 * T + 1] * 3, c = Idx[3 * T + 2] * 3;
			for (int32 K = 0; K < 3; ++K) Cen[3 * T + K] = (Pos[a + K] + Pos[b + K] + Pos[c + K]) / 3.f;
		}
		C.ClusterOrder.SetNumUninitialized(M);
		for (int32 I = 0; I < M; ++I) C.ClusterOrder[I] = I;
		C.ClusterStart.Reset(); C.ClusterCount.Reset();
		TArray<int32> Stack; Stack.Add(0); Stack.Add(M);
		while (Stack.Num())
		{
			const int32 End = Stack.Pop(EAllowShrinking::No), Start = Stack.Pop(EAllowShrinking::No);
			if (End - Start <= MaxPer)
			{
				if (End > Start) { C.ClusterStart.Add(Start); C.ClusterCount.Add(End - Start); }
				continue;
			}
			FVector3f Lo(TNumericLimits<float>::Max()), Hi(-TNumericLimits<float>::Max());
			for (int32 Q = Start; Q < End; ++Q)
			{
				const uint32 T = C.ClusterOrder[Q];
				const FVector3f P(Cen[3 * T], Cen[3 * T + 1], Cen[3 * T + 2]);
				Lo = FVector3f::Min(Lo, P); Hi = FVector3f::Max(Hi, P);
			}
			const FVector3f E = Hi - Lo;
			const int32 Axis = (E.X >= E.Y && E.X >= E.Z) ? 0 : (E.Y >= E.Z ? 1 : 2);
			TArrayView<uint32> View(C.ClusterOrder.GetData() + Start, End - Start);
			Algo::Sort(View, [&Cen, Axis](uint32 A, uint32 B) { return Cen[3 * A + Axis] < Cen[3 * B + Axis] || (Cen[3 * A + Axis] == Cen[3 * B + Axis] && A < B); });
			const int32 Mid = (Start + End) >> 1;
			Stack.Add(Mid); Stack.Add(End);
			Stack.Add(Start); Stack.Add(Mid);
		}
	}

	void ComputeClusterBoundsInto(const TArray<float>& Pos, const TArray<uint32>& Idx, const FMeshCache& C, TArray<double>& Out)
	{
		const int32 K = C.ClusterStart.Num();
		Out.SetNumUninitialized(K * 6);
		for (int32 k = 0; k < K; ++k)
		{
			double x0 = DBL_MAX, y0 = DBL_MAX, z0 = DBL_MAX, x1 = -DBL_MAX, y1 = -DBL_MAX, z1 = -DBL_MAX;
			for (uint32 Q = C.ClusterStart[k], E = C.ClusterStart[k] + C.ClusterCount[k]; Q < E; ++Q)
			{
				const uint32 T = C.ClusterOrder[Q];
				for (int32 c = 0; c < 3; ++c)
				{
					const int32 V = Idx[3 * T + c] * 3;
					x0 = FMath::Min<double>(x0, Pos[V]); x1 = FMath::Max<double>(x1, Pos[V]);
					y0 = FMath::Min<double>(y0, Pos[V + 1]); y1 = FMath::Max<double>(y1, Pos[V + 1]);
					z0 = FMath::Min<double>(z0, Pos[V + 2]); z1 = FMath::Max<double>(z1, Pos[V + 2]);
				}
			}
			double* B = &Out[6 * k];
			B[0] = x0; B[1] = y0; B[2] = z0; B[3] = x1; B[4] = y1; B[5] = z1;
		}
	}

	// ================================================== topology (islands / boundary)
	static void AnalyzeTopology(const TArray<uint32>& Idx, FMeshCache& C)
	{
		const int32 M = Idx.Num() / 3;
		const int64 W = FMath::Max(C.WeldCount, 1);
		FUnionFind UF(C.WeldCount);
		const TArray<int32>& Wid = C.WeldId;
		for (int32 T = 0; T < M; ++T)
		{
			const int32 a = Wid[Idx[3 * T]], b = Wid[Idx[3 * T + 1]], c = Wid[Idx[3 * T + 2]];
			if (a == b || b == c || a == c) continue;
			UF.Union(a, b); UF.Union(b, c);
		}
		C.TriIsland.Init(-1, M);
		TMap<int32, int32> IslandOfRoot;
		int32 Islands = 0;
		for (int32 T = 0; T < M; ++T)
		{
			const int32 a = Wid[Idx[3 * T]], b = Wid[Idx[3 * T + 1]], c = Wid[Idx[3 * T + 2]];
			if (a == b || b == c || a == c) continue;
			const int32 R = UF.Find(a);
			int32* Id = IslandOfRoot.Find(R);
			if (!Id) Id = &IslandOfRoot.Add(R, Islands++);
			C.TriIsland[T] = *Id;
		}
		C.IslandCount = Islands;
		TMap<int64, int32> EdgeIndex;
		TArray<int32> ECount, EA, EB, EI;
		for (int32 T = 0; T < M; ++T)
		{
			if (C.TriIsland[T] < 0) continue;
			for (int32 K = 0; K < 3; ++K)
			{
				const int32 Va = Idx[3 * T + K], Vb = Idx[3 * T + (K + 1) % 3];
				const int64 Wa = Wid[Va], Wb = Wid[Vb];
				const int64 Key = Wa < Wb ? Wa * W + Wb : Wb * W + Wa;
				if (int32* E = EdgeIndex.Find(Key)) ECount[*E]++;
				else { EdgeIndex.Add(Key, ECount.Num()); ECount.Add(1); EA.Add(Va); EB.Add(Vb); EI.Add(C.TriIsland[T]); }
			}
		}
		C.BA.Reset(); C.BB.Reset(); C.BIsland.Reset();
		for (int32 E = 0; E < ECount.Num(); ++E)
		{
			if (ECount[E] == 1) { C.BA.Add(EA[E]); C.BB.Add(EB[E]); C.BIsland.Add(EI[E]); }
		}
	}

	static void FinalizeCache(FSlMesh& Mesh, TArray<int32>&& WeldId, TArray<int32>&& Rep, double WeldTol)
	{
		TSharedPtr<FMeshCache, ESPMode::ThreadSafe> C = MakeShared<FMeshCache, ESPMode::ThreadSafe>();
		C->WeldId = MoveTemp(WeldId);
		C->Rep = MoveTemp(Rep);
		C->WeldCount = C->Rep.Num();
		C->WeldTol = WeldTol;
		C->Bounds = ComputeBounds(Mesh.A[A_Pos]);
		BuildClusters(Mesh.A[A_Pos], Mesh.Indices, 64, *C);
		ComputeClusterBoundsInto(Mesh.A[A_Pos], Mesh.Indices, *C, C->ClusterBounds);
		AnalyzeTopology(Mesh.Indices, *C);
		if (Mesh.IsSkinned())
		{
			// for ray tests straight from a pose: a cluster can only move with the bones that weight it.
			// Built here (on the slicing worker for cut pieces) rather than on the first ray at it.
			const TArray<float>& J = Mesh.A[A_Jnt];
			const TArray<float>& Wt = Mesh.A[A_Wgt];
			const int32 K = C->ClusterStart.Num();
			C->ClusterSlots.SetNum(K);
			for (int32 k = 0; k < K; ++k)
			{
				TArray<uint16>& S = C->ClusterSlots[k];
				for (uint32 q = C->ClusterStart[k], qe = q + C->ClusterCount[k]; q < qe; ++q)
					for (int32 e = 0; e < 3; ++e)
					{
						const int32 V = Mesh.Indices[3 * C->ClusterOrder[q] + e];
						for (int32 j = 0; j < 4; ++j) if (Wt[4 * V + j] > 0) S.AddUnique((uint16)J[4 * V + j]);
					}
			}
		}
		Mesh.Cache = C;
	}

	void PrepareMesh(FSlMesh& Mesh)
	{
		FillDefaults(Mesh);
		const FBounds B = ComputeBounds(Mesh.A[A_Pos]);
		const double Tol = FMath::Max(B.Diag * 1e-5, 1e-9);
		TArray<int32> WeldId, Rep;
		WeldPositions(Mesh.A[A_Pos], Tol, WeldId, Rep);
		FinalizeCache(Mesh, MoveTemp(WeldId), MoveTemp(Rep), Tol);
	}

	// Exact weld derived from topological keys produced by the slicer (no tolerance needed).
	void FinalizeCacheFromKeys(FSlMesh& Mesh, const TArray<int64>& Keys, double WeldTol)
	{
		const int32 N = Keys.Num();
		TArray<int32> WeldId; WeldId.SetNumUninitialized(N);
		TArray<int32> Rep;
		TMap<int64, int32> Map;
		Map.Reserve(N);
		for (int32 V = 0; V < N; ++V)
		{
			int32* W = Map.Find(Keys[V]);
			if (!W) { W = &Map.Add(Keys[V], Rep.Num()); Rep.Add(V); }
			WeldId[V] = *W;
		}
		FinalizeCache(Mesh, MoveTemp(WeldId), MoveTemp(Rep), WeldTol);
	}

	// An island counts as "open" (a sheet: banner, bowl, cape) when it has boundary edges with no
	// antiparallel partner edge within the gap tolerance. A hairline crack has partners on its
	// opposite lip (including the two lips meeting at the crack tip), so it still counts as closed
	// and gets capped through gap repair. Cut loops from open islands are never capped.
	TArray<uint8> IslandOpenFlags(const FMeshCache& C, const TArray<float>& P, double GapTol)
	{
		const int32 NI = C.IslandCount;
		TArray<uint8> Open; Open.SetNumZeroed(NI);
		const int32 B = C.BA.Num();
		if (B == 0) return Open;
		if (!(GapTol > 0) || B > 1500)
		{
			for (int32 E = 0; E < B; ++E) Open[C.BIsland[E]] = 1;
			return Open;
		}
		struct FSeg { FVector3d A, B, D; double L; };
		TArray<FSeg> Seg; Seg.SetNumUninitialized(B);
		for (int32 E = 0; E < B; ++E)
		{
			const int32 a = C.BA[E] * 3, b = C.BB[E] * 3;
			FSeg& S = Seg[E];
			S.A = FVector3d(P[a], P[a + 1], P[a + 2]);
			S.B = FVector3d(P[b], P[b + 1], P[b + 2]);
			const FVector3d D = S.B - S.A;
			S.L = D.Length();
			S.D = S.L > 0 ? D / S.L : FVector3d::ZeroVector;
		}
		const double Tol = GapTol * 1.01, Tol2 = Tol * Tol;
		TArray<double> OpenLen; OpenLen.SetNumZeroed(NI);
		for (int32 E = 0; E < B; ++E)
		{
			const FSeg& S = Seg[E];
			if (S.L == 0) continue;
			const FVector3d Mid = (S.A + S.B) * 0.5;
			bool bPartnered = false;
			for (int32 F = 0; F < B && !bPartnered; ++F)
			{
				if (F == E) continue;
				const FSeg& G = Seg[F];
				if (G.L == 0) continue;
				if (FVector3d::DotProduct(S.D, G.D) > -0.3) continue;
				const FVector3d GMid = (G.A + G.B) * 0.5;
				const double R = G.L * 0.5 + Tol;
				if ((Mid - GMid).SquaredLength() > R * R) continue;
				const double T = FMath::Clamp(FVector3d::DotProduct(Mid - G.A, G.D), 0.0, G.L);
				if ((G.A + G.D * T - Mid).SquaredLength() <= Tol2) bPartnered = true;
			}
			if (!bPartnered) OpenLen[C.BIsland[E]] += S.L;
		}
		for (int32 I = 0; I < NI; ++I) Open[I] = OpenLen[I] > 2 * GapTol ? 1 : 0;
		return Open;
	}

	// ============================================================= analysis
	double SignedVolume(const TArray<float>& P, const TArray<uint32>& Idx)
	{
		double V = 0;
		for (int32 T = 0; T + 2 < Idx.Num(); T += 3)
		{
			const int32 a = Idx[T] * 3, b = Idx[T + 1] * 3, c = Idx[T + 2] * 3;
			V += (double)P[a] * ((double)P[b + 1] * P[c + 2] - (double)P[b + 2] * P[c + 1])
				- (double)P[a + 1] * ((double)P[b] * P[c + 2] - (double)P[b + 2] * P[c])
				+ (double)P[a + 2] * ((double)P[b] * P[c + 1] - (double)P[b + 1] * P[c]);
		}
		return V / 6;
	}

	FWatertight WatertightReport(const FSlMesh& Mesh)
	{
		FWatertight R;
		const FMeshCache& C = *Mesh.Cache;
		const int64 W = FMath::Max(C.WeldCount, 1);
		TMap<int64, int32> Dir;
		for (int32 T = 0; T + 2 < Mesh.Indices.Num(); T += 3)
		{
			const int64 w[3] = { C.WeldId[Mesh.Indices[T]], C.WeldId[Mesh.Indices[T + 1]], C.WeldId[Mesh.Indices[T + 2]] };
			if (w[0] == w[1] || w[1] == w[2] || w[0] == w[2]) { R.Degenerate++; continue; }
			for (int32 K = 0; K < 3; ++K) Dir.FindOrAdd(w[K] * W + w[(K + 1) % 3])++;
		}
		for (const TPair<int64, int32>& It : Dir)
		{
			const int64 A = It.Key / W, B = It.Key - A * W;
			const int32* Rev = Dir.Find(B * W + A);
			const int32 RevC = Rev ? *Rev : 0;
			if (It.Value > 1) R.NonManifold++;
			if (RevC == 0) R.Boundary++;
			else if (RevC != It.Value) R.Flipped++;
		}
		return R;
	}

	// ============================================================== skinning
	void BlendMatrix(const TArray<FAff>& Pal, const float* J, const float* Wt, FAff& Out)
	{
		for (double& V : Out.M) V = 0;
		for (int32 K = 0; K < 4; ++K)
		{
			const double W = Wt[K];
			if (W == 0) continue;
			const FAff& S = Pal[(int32)J[K]];
			for (int32 I = 0; I < 12; ++I) Out.M[I] += W * S.M[I];
		}
	}

	void SkinPositions(const FSlMesh& Mesh, const TArray<FAff>& Palette, TArray<float>& OutPos)
	{
		const int32 N = Mesh.VertexCount;
		OutPos.SetNumUninitialized(N * 3);
		FAff M;
		for (int32 V = 0; V < N; ++V)
		{
			BlendMatrix(Palette, &Mesh.A[A_Jnt][4 * V], &Mesh.A[A_Wgt][4 * V], M);
			const FVector3d P = M.Point(Mesh.Pos(V));
			OutPos[3 * V] = P.X; OutPos[3 * V + 1] = P.Y; OutPos[3 * V + 2] = P.Z;
		}
	}

	// CPU skinning of position, normal and tangent (the same blend the renderer uses).
	void SkinAttributes(const FSlMesh& Mesh, const TArray<FAff>& Palette, TArray<float>& OP, TArray<float>& ON, TArray<float>& OT)
	{
		const int32 N = Mesh.VertexCount;
		OP.SetNumUninitialized(N * 3); ON.SetNumUninitialized(N * 3); OT.SetNumUninitialized(N * 4);
		const TArray<float>& Nr = Mesh.A[A_Nrm];
		const TArray<float>& Tg = Mesh.A[A_Tan];
		FAff M;
		for (int32 V = 0; V < N; ++V)
		{
			BlendMatrix(Palette, &Mesh.A[A_Jnt][4 * V], &Mesh.A[A_Wgt][4 * V], M);
			const FVector3d P = M.Point(Mesh.Pos(V));
			OP[3 * V] = P.X; OP[3 * V + 1] = P.Y; OP[3 * V + 2] = P.Z;
			FVector3d Nv = M.Vector(FVector3d(Nr[3 * V], Nr[3 * V + 1], Nr[3 * V + 2]));
			double L = Nv.Length(); if (L <= 0) L = 1;
			ON[3 * V] = Nv.X / L; ON[3 * V + 1] = Nv.Y / L; ON[3 * V + 2] = Nv.Z / L;
			FVector3d Tv = M.Vector(FVector3d(Tg[4 * V], Tg[4 * V + 1], Tg[4 * V + 2]));
			L = Tv.Length(); if (L <= 0) L = 1;
			OT[4 * V] = Tv.X / L; OT[4 * V + 1] = Tv.Y / L; OT[4 * V + 2] = Tv.Z / L; OT[4 * V + 3] = Tg[4 * V + 3];
		}
	}

	// Merge two influence sets at parameter T, keep the 4 strongest, renormalize.
	void MergeWeights(const float* J, const float* Wt, int32 A, int32 B, double T, TArray<float>& OutJ, TArray<float>& OutW)
	{
		int32 Js[8]; double Ws[8]; int32 Cnt = 0;
		for (int32 S = 0; S < 2; ++S)
		{
			const int32 V = S == 0 ? A : B;
			const double F = S == 0 ? 1 - T : T;
			for (int32 K = 0; K < 4; ++K)
			{
				const double W = Wt[4 * V + K] * F;
				if (!(W > 0)) continue;
				const int32 Jj = (int32)J[4 * V + K];
				int32 At = -1;
				for (int32 Q = 0; Q < Cnt; ++Q) if (Js[Q] == Jj) { At = Q; break; }
				if (At >= 0) Ws[At] += W; else { Js[Cnt] = Jj; Ws[Cnt] = W; ++Cnt; }
			}
		}
		int32 Ord[8];
		for (int32 I = 0; I < Cnt; ++I) Ord[I] = I;
		for (int32 I = 1; I < Cnt; ++I) // insertion sort: strongest first, ties by slot
		{
			const int32 X = Ord[I];
			int32 K = I - 1;
			while (K >= 0 && (Ws[Ord[K]] < Ws[X] || (Ws[Ord[K]] == Ws[X] && Js[Ord[K]] > Js[X]))) { Ord[K + 1] = Ord[K]; --K; }
			Ord[K + 1] = X;
		}
		const int32 Keep = FMath::Min(4, Cnt);
		double Sum = 0;
		for (int32 K = 0; K < Keep; ++K) Sum += Ws[Ord[K]];
		for (int32 K = 0; K < 4; ++K)
		{
			if (K < Keep && Sum > 0) { OutJ.Add((float)Js[Ord[K]]); OutW.Add((float)(Ws[Ord[K]] / Sum)); }
			else if (K == 0 && Keep == 0) { OutJ.Add(J[4 * A]); OutW.Add(1.f); }
			else { OutJ.Add(0.f); OutW.Add(0.f); }
		}
	}

	// Reduced skeleton: the bones that deform this fragment plus their ancestors (so parent chains
	// and rest transforms stay valid), with skin bind slots remapped.
	FTrimmed TrimSkeleton(const FSkeleton& Skel, const TArray<int32>& Binds, const TArray<FAff>& InverseBinds, const TArray<float>& Joints, const TArray<float>& Weights)
	{
		const int32 B = Skel.Num(), S = Binds.Num();
		TArray<uint8> UsedSlot; UsedSlot.SetNumZeroed(S);
		for (int32 I = 0; I < Weights.Num(); ++I) if (Weights[I] > 0) UsedSlot[(int32)Joints[I]] = 1;
		TArray<uint8> Keep; Keep.SetNumZeroed(B);
		for (int32 s = 0; s < S; ++s)
		{
			if (!UsedSlot[s]) continue;
			int32 b = Binds[s];
			while (b >= 0 && !Keep[b]) { Keep[b] = 1; b = Skel.Parents[b]; }
		}
		// topological order: every kept parent before its children
		TArray<int32> Order;
		TArray<uint8> Placed; Placed.SetNumZeroed(B);
		TFunction<void(int32)> Place = [&](int32 b)
		{
			if (Placed[b]) return;
			const int32 P = Skel.Parents[b];
			if (P >= 0) Place(P);
			Placed[b] = 1; Order.Add(b);
		};
		for (int32 b = 0; b < B; ++b) if (Keep[b]) Place(b);
		TArray<int32> NewIndex; NewIndex.Init(-1, B);
		for (int32 I = 0; I < Order.Num(); ++I) NewIndex[Order[I]] = I;
		FTrimmed R;
		for (int32 I = 0; I < Order.Num(); ++I)
		{
			const int32 b = Order[I];
			R.Skeleton.Names.Add(Skel.Names[b]);
			R.Skeleton.Parents.Add(Skel.Parents[b] >= 0 ? NewIndex[Skel.Parents[b]] : -1);
			R.Skeleton.RestT.Add(Skel.RestT[b]);
			R.Skeleton.RestR.Add(Skel.RestR[b]);
		}
		TArray<int32> SlotMap; SlotMap.Init(-1, S);
		for (int32 s = 0; s < S; ++s)
		{
			if (!UsedSlot[s]) continue;
			SlotMap[s] = R.Binds.Num();
			R.Binds.Add(NewIndex[Binds[s]]);
			R.InverseBinds.Add(InverseBinds[s]);
		}
		R.Joints.SetNumUninitialized(Joints.Num());
		for (int32 I = 0; I < Joints.Num(); ++I) R.Joints[I] = Weights[I] > 0 ? (float)SlotMap[(int32)Joints[I]] : 0.f;
		return R;
	}

	// ============================================================= convex hull
	static const TArray<FVector3d>& HullDirs()
	{
		static const TArray<FVector3d> Dirs = []()
		{
			TArray<FVector3d> D;
			const int32 K = 56;
			const double Ga = PI * (3 - FMath::Sqrt(5.0));
			for (int32 I = 0; I < K; ++I)
			{
				const double Y = 1 - 2 * (I + 0.5) / K, R = FMath::Sqrt(FMath::Max(0.0, 1 - Y * Y)), A = I * Ga;
				D.Add(FVector3d(FMath::Cos(A) * R, Y, FMath::Sin(A) * R));
			}
			D.Add(FVector3d(1, 0, 0)); D.Add(FVector3d(-1, 0, 0)); D.Add(FVector3d(0, 1, 0));
			D.Add(FVector3d(0, -1, 0)); D.Add(FVector3d(0, 0, 1)); D.Add(FVector3d(0, 0, -1));
			return D;
		}();
		return Dirs;
	}

	static bool HullFromPoints(const TArray<FVector3d>& Pts, double Eps, FHull& Out)
	{
		const int32 N = Pts.Num();
		if (N < 4) return false;
		int32 I0 = 0, I1 = 0; double Best = -1;
		for (int32 Ax = 0; Ax < 3; ++Ax)
		{
			int32 Lo = 0, Hi = 0;
			for (int32 I = 1; I < N; ++I) { if (Pts[I][Ax] < Pts[Lo][Ax]) Lo = I; if (Pts[I][Ax] > Pts[Hi][Ax]) Hi = I; }
			const double E = Pts[Hi][Ax] - Pts[Lo][Ax];
			if (E > Best) { Best = E; I0 = Lo; I1 = Hi; }
		}
		if (Best <= Eps) return false;
		const FVector3d D01 = Pts[I1] - Pts[I0];
		int32 I2 = -1; Best = Eps * D01.Length();
		for (int32 I = 0; I < N; ++I)
		{
			const double L = FVector3d::CrossProduct(D01, Pts[I] - Pts[I0]).Length();
			if (L > Best) { Best = L; I2 = I; }
		}
		if (I2 < 0) return false;
		const FVector3d Nrm = FVector3d::CrossProduct(D01, Pts[I2] - Pts[I0]);
		const double NL = Nrm.Length();
		int32 I3 = -1; Best = Eps;
		for (int32 I = 0; I < N; ++I)
		{
			const double Dd = FMath::Abs(FVector3d::DotProduct(Nrm, Pts[I] - Pts[I0])) / NL;
			if (Dd > Best) { Best = Dd; I3 = I; }
		}
		if (I3 < 0) return false;
		struct FFace { int32 A, B, C; FVector3d N; double D; bool bAlive; };
		TArray<FFace> Faces;
		auto AddFace = [&](int32 A, int32 B, int32 C)
		{
			FVector3d Nn = FVector3d::CrossProduct(Pts[B] - Pts[A], Pts[C] - Pts[A]);
			const double L = Nn.Length();
			Nn = L > 0 ? Nn / L : FVector3d(0, 0, 1);
			Faces.Add({ A, B, C, Nn, FVector3d::DotProduct(Nn, Pts[A]), true });
		};
		const FVector3d G = (Pts[I0] + Pts[I1] + Pts[I2] + Pts[I3]) / 4;
		const int32 Init[4][3] = { { I0, I1, I2 }, { I0, I1, I3 }, { I0, I2, I3 }, { I1, I2, I3 } };
		for (const auto& F : Init)
		{
			const FVector3d Nn = FVector3d::CrossProduct(Pts[F[1]] - Pts[F[0]], Pts[F[2]] - Pts[F[0]]);
			if (FVector3d::DotProduct(Nn, G - Pts[F[0]]) > 0) AddFace(F[0], F[2], F[1]); else AddFace(F[0], F[1], F[2]);
		}
		for (int32 P = 0; P < N; ++P)
		{
			if (P == I0 || P == I1 || P == I2 || P == I3) continue;
			const FVector3d& PP = Pts[P];
			TArray<int32> Visible;
			for (int32 F = 0; F < Faces.Num(); ++F) if (Faces[F].bAlive && FVector3d::DotProduct(Faces[F].N, PP) - Faces[F].D > Eps) Visible.Add(F);
			if (Visible.Num() == 0) continue;
			TSet<int64> VisEdges;
			for (int32 F : Visible) { const FFace& Fc = Faces[F]; VisEdges.Add((int64)Fc.A * N + Fc.B); VisEdges.Add((int64)Fc.B * N + Fc.C); VisEdges.Add((int64)Fc.C * N + Fc.A); }
			TArray<int32> Horizon;
			for (int32 F : Visible)
			{
				const FFace Fc = Faces[F];
				const int32 E[3][2] = { { Fc.A, Fc.B }, { Fc.B, Fc.C }, { Fc.C, Fc.A } };
				for (const auto& Ed : E) if (!VisEdges.Contains((int64)Ed[1] * N + Ed[0])) { Horizon.Add(Ed[0]); Horizon.Add(Ed[1]); }
			}
			for (int32 F : Visible) Faces[F].bAlive = false;
			for (int32 H = 0; H + 1 < Horizon.Num(); H += 2) AddFace(Horizon[H], Horizon[H + 1], P);
		}
		TMap<int32, int32> Remap;
		Out.Verts.Reset(); Out.Faces.Reset();
		for (const FFace& F : Faces)
		{
			if (!F.bAlive) continue;
			for (int32 V : { F.A, F.B, F.C })
			{
				int32* R = Remap.Find(V);
				if (!R) { R = &Remap.Add(V, Out.Verts.Num()); Out.Verts.Add(FVector3f(Pts[V])); }
				Out.Faces.Add((uint16)*R);
			}
		}
		return Out.Faces.Num() >= 12;
	}

	// Convex hull approximated with support points along ~60 directions.
	FHull ConvexHull(const TArray<float>& Pos)
	{
		const int32 N = Pos.Num() / 3;
		const FBounds B = ComputeBounds(Pos);
		const double Diag = FMath::Max(B.Diag, 1e-6);
		const double Eps = Diag * 1e-6;
		TSet<int32> Sel;
		if (N > 0)
		{
			for (const FVector3d& D : HullDirs())
			{
				int32 Bi = 0; double Bv = -DBL_MAX;
				for (int32 I = 0; I < N; ++I)
				{
					const double V = Pos[3 * I] * D.X + Pos[3 * I + 1] * D.Y + Pos[3 * I + 2] * D.Z;
					if (V > Bv) { Bv = V; Bi = I; }
				}
				Sel.Add(Bi);
			}
		}
		TArray<FVector3d> Pts;
		for (int32 I : Sel) Pts.Add(FVector3d(Pos[3 * I], Pos[3 * I + 1], Pos[3 * I + 2]));
		FHull H;
		if (!HullFromPoints(Pts, Eps, H))
		{
			// flat or degenerate piece: a thin box around its bounds
			const double Thick = Diag * 0.02;
			FVector3d Lo = B.Min, Hi = B.Max;
			for (int32 K = 0; K < 3; ++K)
			{
				if (Hi[K] - Lo[K] < Thick) { const double C = (Hi[K] + Lo[K]) / 2; Lo[K] = C - Thick / 2; Hi[K] = C + Thick / 2; }
			}
			TArray<FVector3d> Box;
			for (int32 I = 0; I < 8; ++I) Box.Add(FVector3d((I & 1) ? Hi.X : Lo.X, (I & 2) ? Hi.Y : Lo.Y, (I & 4) ? Hi.Z : Lo.Z));
			HullFromPoints(Box, Eps, H);
			H.bFlat = true;
		}
		return H;
	}

	void MassProperties(const FHull& H, double& OutVolume, FVector3d& OutCom)
	{
		double Vol = 0; FVector3d C = FVector3d::ZeroVector;
		for (int32 F = 0; F + 2 < H.Faces.Num(); F += 3)
		{
			const FVector3d A(H.Verts[H.Faces[F]]), B(H.Verts[H.Faces[F + 1]]), Q(H.Verts[H.Faces[F + 2]]);
			const double V = FVector3d::DotProduct(A, FVector3d::CrossProduct(B, Q)) / 6;
			Vol += V;
			C += (A + B + Q) * (V / 4);
		}
		OutVolume = Vol;
		OutCom = FMath::Abs(Vol) > 1e-15 ? C / Vol : FVector3d::ZeroVector;
	}

	// ============================================================ triangulation
	// Ear clipping with hole bridging on a circular doubly linked list. The structure follows
	// mapbox/earcut (ISC License, Copyright (c) 2016, Mapbox), with one change: collinear vertices
	// are retired with zero-area triangles instead of being dropped, so every loop vertex stays
	// referenced and the cap remains watertight with the sides (no T-junctions).
	namespace Earcut
	{
		struct FNode { int32 I; double X, Y; int32 Prev, Next; bool bSteiner; };
		struct FCtx
		{
			TArray<FNode> N;
			TArray<int32>* Tris = nullptr;
			FNode& operator[](int32 K) { return N[K]; }
		};

		static int32 Insert(FCtx& C, int32 I, double X, double Y, int32 Last)
		{
			const int32 P = C.N.Add({ I, X, Y, -1, -1, false });
			if (Last < 0) { C[P].Prev = P; C[P].Next = P; }
			else { C[P].Next = C[Last].Next; C[P].Prev = Last; C[C[Last].Next].Prev = P; C[Last].Next = P; }
			return P;
		}
		static void Remove(FCtx& C, int32 P) { C[C[P].Next].Prev = C[P].Prev; C[C[P].Prev].Next = C[P].Next; }
		static bool Equals(FCtx& C, int32 A, int32 B) { return C[A].X == C[B].X && C[A].Y == C[B].Y; }
		static double Area(FCtx& C, int32 P, int32 Q, int32 R) { return (C[Q].Y - C[P].Y) * (C[R].X - C[Q].X) - (C[Q].X - C[P].X) * (C[R].Y - C[Q].Y); }
		static bool PointInTriangle(double ax, double ay, double bx, double by, double cx, double cy, double px, double py)
		{
			return (cx - px) * (ay - py) >= (ax - px) * (cy - py) && (ax - px) * (by - py) >= (bx - px) * (ay - py) && (bx - px) * (cy - py) >= (cx - px) * (by - py);
		}
		static double SignedAreaFlat(const TArray<double>& D, int32 Start, int32 End)
		{
			double Sum = 0;
			for (int32 I = Start, J = End - 2; I < End; I += 2) { Sum += (D[J] - D[I]) * (D[I + 1] + D[J + 1]); J = I; }
			return Sum;
		}
		static int32 LinkedList(FCtx& C, const TArray<double>& D, int32 Start, int32 End, bool bClockwise)
		{
			int32 Last = -1;
			if (End - Start < 2) return -1;
			if (bClockwise == (SignedAreaFlat(D, Start, End) > 0)) { for (int32 I = Start; I < End; I += 2) Last = Insert(C, I / 2, D[I], D[I + 1], Last); }
			else { for (int32 I = End - 2; I >= Start; I -= 2) Last = Insert(C, I / 2, D[I], D[I + 1], Last); }
			if (Last >= 0 && Equals(C, Last, C[Last].Next)) { const int32 Nx = C[Last].Next; Remove(C, Last); Last = Nx; }
			return Last;
		}
		static void Emit(FCtx& C, int32 A, int32 B, int32 Cc) { C.Tris->Add(C[A].I); C.Tris->Add(C[B].I); C.Tris->Add(C[Cc].I); }
		static int32 FilterPoints(FCtx& C, int32 Start, int32 End)
		{
			if (Start < 0) return Start;
			if (End < 0) End = Start;
			int32 P = Start; bool bAgain;
			do
			{
				bAgain = false;
				if (!C[P].bSteiner && (Equals(C, P, C[P].Next) || Area(C, C[P].Prev, P, C[P].Next) == 0))
				{
					const int32 Pv = C[P].Prev, Nx = C[P].Next;
					if (!Equals(C, P, Nx) && C[Pv].I != C[P].I && C[Nx].I != C[P].I && C[Pv].I != C[Nx].I) Emit(C, Pv, P, Nx); // zero-area: keeps P referenced
					Remove(C, P);
					P = End = Pv;
					if (P == C[P].Next) break;
					bAgain = true;
				}
				else P = C[P].Next;
			} while (bAgain || P != End);
			return End;
		}
		static bool IsEar(FCtx& C, int32 Ear)
		{
			const int32 A = C[Ear].Prev, B = Ear, Cc = C[Ear].Next;
			if (Area(C, A, B, Cc) >= 0) return false;
			const double ax = C[A].X, bx = C[B].X, cx = C[Cc].X, ay = C[A].Y, by = C[B].Y, cy = C[Cc].Y;
			const double x0 = FMath::Min3(ax, bx, cx), y0 = FMath::Min3(ay, by, cy), x1 = FMath::Max3(ax, bx, cx), y1 = FMath::Max3(ay, by, cy);
			int32 P = C[Cc].Next;
			while (P != A)
			{
				const FNode& Pn = C[P];
				if (Pn.X >= x0 && Pn.X <= x1 && Pn.Y >= y0 && Pn.Y <= y1 && !(ax == Pn.X && ay == Pn.Y) &&
					PointInTriangle(ax, ay, bx, by, cx, cy, Pn.X, Pn.Y) && Area(C, Pn.Prev, P, Pn.Next) >= 0) return false;
				P = Pn.Next;
			}
			return true;
		}
		static int32 Sign(double V) { return V > 0 ? 1 : (V < 0 ? -1 : 0); }
		static bool OnSegment(FCtx& C, int32 P, int32 Q, int32 R)
		{
			return C[Q].X <= FMath::Max(C[P].X, C[R].X) && C[Q].X >= FMath::Min(C[P].X, C[R].X) && C[Q].Y <= FMath::Max(C[P].Y, C[R].Y) && C[Q].Y >= FMath::Min(C[P].Y, C[R].Y);
		}
		static bool Intersects(FCtx& C, int32 P1, int32 Q1, int32 P2, int32 Q2)
		{
			const int32 O1 = Sign(Area(C, P1, Q1, P2)), O2 = Sign(Area(C, P1, Q1, Q2)), O3 = Sign(Area(C, P2, Q2, P1)), O4 = Sign(Area(C, P2, Q2, Q1));
			if (O1 != O2 && O3 != O4) return true;
			if (O1 == 0 && OnSegment(C, P1, P2, Q1)) return true;
			if (O2 == 0 && OnSegment(C, P1, Q2, Q1)) return true;
			if (O3 == 0 && OnSegment(C, P2, P1, Q2)) return true;
			if (O4 == 0 && OnSegment(C, P2, Q1, Q2)) return true;
			return false;
		}
		static bool LocallyInside(FCtx& C, int32 A, int32 B)
		{
			return Area(C, C[A].Prev, A, C[A].Next) < 0 ?
				Area(C, A, B, C[A].Next) >= 0 && Area(C, A, C[A].Prev, B) >= 0 :
				Area(C, A, B, C[A].Prev) < 0 || Area(C, A, C[A].Next, B) < 0;
		}
		static bool IntersectsPolygon(FCtx& C, int32 A, int32 B)
		{
			int32 P = A;
			do
			{
				const int32 Nx = C[P].Next;
				if (C[P].I != C[A].I && C[Nx].I != C[A].I && C[P].I != C[B].I && C[Nx].I != C[B].I && Intersects(C, P, Nx, A, B)) return true;
				P = Nx;
			} while (P != A);
			return false;
		}
		static bool MiddleInside(FCtx& C, int32 A, int32 B)
		{
			int32 P = A; bool bInside = false;
			const double Px = (C[A].X + C[B].X) / 2, Py = (C[A].Y + C[B].Y) / 2;
			do
			{
				const FNode& Pn = C[P]; const FNode& Nn = C[Pn.Next];
				if (((Pn.Y > Py) != (Nn.Y > Py)) && Nn.Y != Pn.Y && (Px < (Nn.X - Pn.X) * (Py - Pn.Y) / (Nn.Y - Pn.Y) + Pn.X)) bInside = !bInside;
				P = Pn.Next;
			} while (P != A);
			return bInside;
		}
		static bool IsValidDiagonal(FCtx& C, int32 A, int32 B)
		{
			return C[C[A].Next].I != C[B].I && C[C[A].Prev].I != C[B].I && !IntersectsPolygon(C, A, B) &&
				((LocallyInside(C, A, B) && LocallyInside(C, B, A) && MiddleInside(C, A, B) &&
					(Area(C, C[A].Prev, A, C[B].Prev) != 0 || Area(C, A, C[B].Prev, B) != 0)) ||
					(Equals(C, A, B) && Area(C, C[A].Prev, A, C[A].Next) > 0 && Area(C, C[B].Prev, B, C[B].Next) > 0));
		}
		static int32 SplitPolygon(FCtx& C, int32 A, int32 B)
		{
			const int32 A2 = C.N.Add({ C[A].I, C[A].X, C[A].Y, -1, -1, false });
			const int32 B2 = C.N.Add({ C[B].I, C[B].X, C[B].Y, -1, -1, false });
			const int32 An = C[A].Next, Bp = C[B].Prev;
			C[A].Next = B; C[B].Prev = A;
			C[A2].Next = An; C[An].Prev = A2;
			C[B2].Next = A2; C[A2].Prev = B2;
			C[Bp].Next = B2; C[B2].Prev = Bp;
			return B2;
		}
		static int32 CureLocalIntersections(FCtx& C, int32 Start)
		{
			if (Start < 0) return Start;
			int32 P = Start;
			do
			{
				const int32 A = C[P].Prev, B = C[C[P].Next].Next;
				if (!Equals(C, A, B) && Intersects(C, A, P, C[P].Next, B) && LocallyInside(C, A, B) && LocallyInside(C, B, A))
				{
					Emit(C, A, P, B);
					const int32 Nx = C[P].Next;
					Remove(C, P);
					Remove(C, Nx);
					P = Start = B;
				}
				P = C[P].Next;
			} while (P != Start);
			return FilterPoints(C, P, -1);
		}
		static void EarcutLinked(FCtx& C, int32 Ear, int32 Pass, int32 Depth);
		static void SplitEarcut(FCtx& C, int32 Start, int32 Depth)
		{
			int32 A = Start;
			do
			{
				int32 B = C[C[A].Next].Next;
				while (B != C[A].Prev)
				{
					if (C[A].I != C[B].I && IsValidDiagonal(C, A, B))
					{
						int32 Cc = SplitPolygon(C, A, B);
						A = FilterPoints(C, A, C[A].Next);
						Cc = FilterPoints(C, Cc, C[Cc].Next);
						EarcutLinked(C, A, 0, Depth + 1);
						EarcutLinked(C, Cc, 0, Depth + 1);
						return;
					}
					B = C[B].Next;
				}
				A = C[A].Next;
			} while (A != Start);
		}
		static void EarcutLinked(FCtx& C, int32 Ear, int32 Pass, int32 Depth)
		{
			if (Ear < 0 || Depth > 200) return;
			int32 Stop = Ear;
			while (C[Ear].Prev != C[Ear].Next)
			{
				const int32 Prev = C[Ear].Prev, Next = C[Ear].Next;
				if (IsEar(C, Ear))
				{
					Emit(C, Prev, Ear, Next);
					Remove(C, Ear);
					Ear = C[Next].Next;
					Stop = C[Next].Next;
					continue;
				}
				Ear = Next;
				if (Ear == Stop)
				{
					if (Pass == 0) EarcutLinked(C, FilterPoints(C, Ear, -1), 1, Depth + 1);
					else if (Pass == 1) EarcutLinked(C, CureLocalIntersections(C, FilterPoints(C, Ear, -1)), 2, Depth + 1);
					else if (Pass == 2) SplitEarcut(C, Ear, Depth + 1);
					break;
				}
			}
		}
		static int32 GetLeftmost(FCtx& C, int32 Start)
		{
			int32 P = Start, L = Start;
			do { if (C[P].X < C[L].X || (C[P].X == C[L].X && C[P].Y < C[L].Y)) L = P; P = C[P].Next; } while (P != Start);
			return L;
		}
		static bool SectorContainsSector(FCtx& C, int32 M, int32 P) { return Area(C, C[M].Prev, M, C[P].Prev) < 0 && Area(C, C[P].Next, M, C[M].Next) < 0; }
		static int32 FindHoleBridge(FCtx& C, int32 Hole, int32 Outer)
		{
			int32 P = Outer;
			const double Hx = C[Hole].X, Hy = C[Hole].Y;
			double Qx = -DBL_MAX; int32 M = -1;
			do
			{
				const FNode& Pn = C[P]; const FNode& Nn = C[Pn.Next];
				if (Hy <= Pn.Y && Hy >= Nn.Y && Nn.Y != Pn.Y)
				{
					const double X = Pn.X + (Hy - Pn.Y) * (Nn.X - Pn.X) / (Nn.Y - Pn.Y);
					if (X <= Hx && X > Qx)
					{
						Qx = X;
						M = Pn.X < Nn.X ? P : Pn.Next;
						if (X == Hx) return M;
					}
				}
				P = Pn.Next;
			} while (P != Outer);
			if (M < 0) return -1;
			const int32 Stop = M;
			const double Mx = C[M].X, My = C[M].Y;
			double TanMin = DBL_MAX;
			P = M;
			do
			{
				const FNode& Pn = C[P];
				if (Hx >= Pn.X && Pn.X >= Mx && Hx != Pn.X &&
					PointInTriangle(Hy < My ? Hx : Qx, Hy, Mx, My, Hy < My ? Qx : Hx, Hy, Pn.X, Pn.Y))
				{
					const double Tan = FMath::Abs(Hy - Pn.Y) / (Hx - Pn.X);
					if (LocallyInside(C, P, Hole) && (Tan < TanMin || (Tan == TanMin && (Pn.X > C[M].X || (Pn.X == C[M].X && SectorContainsSector(C, M, P))))))
					{
						M = P; TanMin = Tan;
					}
				}
				P = Pn.Next;
			} while (P != Stop);
			return M;
		}
		static int32 EliminateHole(FCtx& C, int32 Hole, int32 Outer)
		{
			const int32 Bridge = FindHoleBridge(C, Hole, Outer);
			if (Bridge < 0) return Outer;
			const int32 BridgeReverse = SplitPolygon(C, Bridge, Hole);
			FilterPoints(C, BridgeReverse, C[BridgeReverse].Next);
			return FilterPoints(C, Bridge, C[Bridge].Next);
		}
	}

	// Closing pass. Ear clipping repairs self-intersecting outlines (skin folded into itself, two
	// interpenetrating parts) by cutting slivers away, which can leave the cap's border different from
	// the outline: the piece then has open edges. Compare the cap's net directed border with the rings
	// (outer in the triangles' rotational sense, holes opposite) and fan-fill every defect cycle, so the
	// border is exactly the outline. A valid outline has no defect and is left untouched.
	static void CloseTriangulation(const TArray<double>& Data, const TArray<int32>& HoleStarts, TArray<int32>& Tris)
	{
		const int32 NP = Data.Num() / 2;
		if (NP < 3) return;
		auto Area2 = [&Data](int32 A, int32 B, int32 C)
		{
			return (Data[2 * B] - Data[2 * A]) * (Data[2 * C + 1] - Data[2 * A + 1]) - (Data[2 * B + 1] - Data[2 * A + 1]) * (Data[2 * C] - Data[2 * A]);
		};
		auto RingArea = [&Data](int32 S, int32 E)
		{
			double A = 0;
			for (int32 i = S, j = E - 1; i < E; j = i++) A += Data[2 * j] * Data[2 * i + 1] - Data[2 * i] * Data[2 * j + 1];
			return A;
		};
		TArray<int32> Starts = { 0 };
		for (int32 H : HoleStarts) if (H > Starts.Last() && H < NP) Starts.Add(H);
		Starts.Add(NP);
		double Sum = 0;
		for (int32 q = 0; q + 2 < Tris.Num(); q += 3) Sum += Area2(Tris[q], Tris[q + 1], Tris[q + 2]);
		const double Sense = Tris.Num() >= 3 ? (Sum >= 0 ? 1.0 : -1.0) : (RingArea(Starts[0], Starts[1]) >= 0 ? 1.0 : -1.0);
		// Net[(lo, hi)] = (cap edges lo->hi) - (cap edges hi->lo) - (wanted border lo->hi) + (wanted hi->lo)
		TMap<int64, int32> Net;
		auto Add = [&Net](int32 U, int32 V, int32 W)
		{
			if (U == V) return;
			if (U < V) Net.FindOrAdd(((int64)U << 32) | (uint32)V) += W;
			else Net.FindOrAdd(((int64)V << 32) | (uint32)U) -= W;
		};
		for (int32 q = 0; q + 2 < Tris.Num(); q += 3) { Add(Tris[q], Tris[q + 1], 1); Add(Tris[q + 1], Tris[q + 2], 1); Add(Tris[q + 2], Tris[q], 1); }
		for (int32 r = 0; r + 1 < Starts.Num(); ++r)
		{
			const int32 S = Starts[r], E = Starts[r + 1];
			if (E - S < 2) continue;
			const double Want = r == 0 ? Sense : -Sense;
			const bool bReverse = (RingArea(S, E) >= 0 ? 1.0 : -1.0) != Want;
			for (int32 i = S; i < E; ++i)
			{
				const int32 U = i, V = i + 1 < E ? i + 1 : S;
				if (bReverse) Add(V, U, -1); else Add(U, V, -1);
			}
		}
		// defect edges still to be added (target minus current), as a directed multigraph
		TMap<int32, TArray<int32>> Out;
		int32 Count = 0;
		for (const TPair<int64, int32>& P : Net)
		{
			if (P.Value == 0) continue;
			const int32 Lo = (int32)(P.Key >> 32), Hi = (int32)(P.Key & 0xffffffff);
			for (int32 k = 0; k < FMath::Abs(P.Value); ++k)
			{
				if (P.Value < 0) Out.FindOrAdd(Lo).Add(Hi); else Out.FindOrAdd(Hi).Add(Lo);
				++Count;
			}
		}
		if (Count == 0) return;
		// split into simple cycles and fan each one (each fan adds exactly its cycle to the border)
		for (TPair<int32, TArray<int32>>& Start : Out)
		{
			while (Start.Value.Num() > 0)
			{
				TArray<int32> Path = { Start.Key };
				int32 U = Start.Key;
				for (int32 Guard = 0; Guard < Count + 2; ++Guard)
				{
					TArray<int32>* Nx = Out.Find(U);
					if (!Nx || Nx->Num() == 0) break; // unbalanced (cannot happen for closed borders): give up on this path
					const int32 V = Nx->Pop(EAllowShrinking::No);
					const int32 At = Path.Find(V);
					if (At == INDEX_NONE) { Path.Add(V); U = V; continue; }
					for (int32 i = At + 1; i + 1 < Path.Num(); ++i) { Tris.Add(Path[At]); Tris.Add(Path[i]); Tris.Add(Path[i + 1]); }
					Path.SetNum(At + 1);
					U = V;
					if (Path.Num() == 1 && V == Start.Key) break;
				}
			}
		}
	}

	TArray<int32> Triangulate2D(const TArray<double>& Data, const TArray<int32>& HoleStarts)
	{
		using namespace Earcut;
		TArray<int32> Tris;
		FCtx C; C.Tris = &Tris;
		C.N.Reserve(Data.Num() + 16);
		const bool bHoles = HoleStarts.Num() > 0;
		const int32 OuterLen = bHoles ? HoleStarts[0] * 2 : Data.Num();
		int32 Outer = LinkedList(C, Data, 0, OuterLen, true);
		if (Outer < 0 || C[Outer].Next == C[Outer].Prev) return Tris;
		if (bHoles)
		{
			TArray<int32> Queue;
			for (int32 I = 0; I < HoleStarts.Num(); ++I)
			{
				const int32 Start = HoleStarts[I] * 2;
				const int32 End = I < HoleStarts.Num() - 1 ? HoleStarts[I + 1] * 2 : Data.Num();
				const int32 L = LinkedList(C, Data, Start, End, false);
				if (L < 0) continue;
				if (L == C[L].Next) C[L].bSteiner = true;
				Queue.Add(GetLeftmost(C, L));
			}
			Queue.Sort([&C](int32 A, int32 B) { return C.N[A].X < C.N[B].X || (C.N[A].X == C.N[B].X && C.N[A].Y < C.N[B].Y); });
			for (int32 H : Queue) Outer = EliminateHole(C, H, Outer);
		}
		EarcutLinked(C, Outer, 0, 0);
		CloseTriangulation(Data, HoleStarts, Tris);
		return Tris;
	}
}
