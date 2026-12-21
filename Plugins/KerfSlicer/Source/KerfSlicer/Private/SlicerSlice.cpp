// Kerf Slicer - SlicerCore: the slicing entry point (port of sliceCore() in js/slicer-core.js).
#include "SlicerCore.h"
#include "HAL/PlatformTime.h"
#include "Algo/Reverse.h"

namespace Kf
{
	void ComputeClusterBoundsInto(const TArray<float>& Pos, const TArray<uint32>& Idx, const FMeshCache& C, TArray<double>& Out);

	namespace
	{
		double NowMs() { return FPlatformTime::Seconds() * 1000.0; }

		// ----------------------------------------------------------- loop building
		// Chain undirected intersection segments (keyed by topological point ids) into closed
		// loops; split pinch points; repair small gaps; leave open chains uncapped.
		struct FLoopResult { TArray<TArray<int32>> Loops, Open; int32 Repaired = 0; };

		FLoopResult BuildLoops(const TArray<int32>& SegA, const TArray<int32>& SegB, TFunctionRef<FVector3d(int32)> PointPos, double GapTol)
		{
			FLoopResult R;
			const int32 S = SegA.Num();
			TMap<int32, TArray<int32>> Adj;
			for (int32 s = 0; s < S; ++s) { Adj.FindOrAdd(SegA[s]).Add(s); Adj.FindOrAdd(SegB[s]).Add(s); }
			TArray<uint8> Used; Used.SetNumZeroed(S);
			auto Grow = [&](TArray<int32>& Chain, TMap<int32, int32>& PosIn) -> bool
			{
				for (;;)
				{
					const int32 Cur = Chain.Last();
					const TArray<int32>& List = Adj.FindChecked(Cur);
					int32 Seg = -1;
					for (int32 Q : List) if (!Used[Q]) { Seg = Q; break; }
					if (Seg < 0) return false;
					Used[Seg] = 1;
					const int32 Nxt = SegA[Seg] == Cur ? SegB[Seg] : SegA[Seg];
					const int32* K = PosIn.Find(Nxt);
					if (!K) { PosIn.Add(Nxt, Chain.Num()); Chain.Add(Nxt); continue; }
					if (*K == 0) return true;
					// pinch point: the part of the chain after the first visit is a closed sub-loop
					const int32 At = *K;
					TArray<int32> Sub(Chain.GetData() + At, Chain.Num() - At);
					Chain.SetNum(At);
					for (int32 P : Sub) PosIn.Remove(P);
					if (Sub.Num() >= 3) R.Loops.Add(MoveTemp(Sub));
					PosIn.Add(Nxt, Chain.Num());
					Chain.Add(Nxt);
				}
			};
			for (int32 s0 = 0; s0 < S; ++s0)
			{
				if (Used[s0]) continue;
				Used[s0] = 1;
				TArray<int32> Chain = { SegA[s0], SegB[s0] };
				TMap<int32, int32> PosIn; PosIn.Add(Chain[0], 0); PosIn.Add(Chain[1], 1);
				if (Grow(Chain, PosIn)) { if (Chain.Num() >= 3) R.Loops.Add(MoveTemp(Chain)); continue; }
				Algo::Reverse(Chain);
				PosIn.Reset();
				for (int32 I = 0; I < Chain.Num(); ++I) PosIn.Add(Chain[I], I);
				if (Grow(Chain, PosIn)) { if (Chain.Num() >= 3) R.Loops.Add(MoveTemp(Chain)); continue; }
				R.Open.Add(MoveTemp(Chain));
			}
			if (GapTol > 0 && R.Open.Num() > 0 && R.Open.Num() <= 256)
			{
				const double Tol2 = GapTol * GapTol;
				for (;;)
				{
					double Best = DBL_MAX; int32 Bi = -1, Be = 0, Bj = -1, Bf = 0;
					for (int32 I = 0; I < R.Open.Num(); ++I)
					{
						const TArray<int32>& Ci = R.Open[I];
						for (int32 Ei = 0; Ei < 2; ++Ei)
						{
							const int32 Pa = Ei == 0 ? Ci[0] : Ci.Last();
							const FVector3d A = PointPos(Pa);
							for (int32 J = I; J < R.Open.Num(); ++J)
							{
								const TArray<int32>& Cj = R.Open[J];
								for (int32 Ej = 0; Ej < 2; ++Ej)
								{
									if (J == I && Ej <= Ei) continue;
									if (J == I && Ci.Num() < 3) continue;
									const int32 Pb = Ej == 0 ? Cj[0] : Cj.Last();
									const double Dd = (A - PointPos(Pb)).SquaredLength();
									if (Dd < Best) { Best = Dd; Bi = I; Be = Ei; Bj = J; Bf = Ej; }
								}
							}
						}
					}
					if (Bi < 0 || Best > Tol2) break;
					R.Repaired++;
					if (Bi == Bj)
					{
						TArray<int32> C = R.Open[Bi];
						if (C[0] == C.Last()) C.Pop();
						if (C.Num() >= 3) R.Loops.Add(MoveTemp(C));
						R.Open.RemoveAt(Bi);
						continue;
					}
					TArray<int32> Ci = R.Open[Bi], Cj = R.Open[Bj];
					if (Be == 0) Algo::Reverse(Ci);
					if (Bf == 1) Algo::Reverse(Cj);
					const int32 Skip = Ci.Last() == Cj[0] ? 1 : 0;
					for (int32 Q = Skip; Q < Cj.Num(); ++Q) Ci.Add(Cj[Q]);
					R.Open[Bi] = MoveTemp(Ci);
					R.Open.RemoveAt(Bj);
				}
			}
			return R;
		}

		// 2D point-in-polygon: 1 inside, 0 outside, -1 on boundary.
		int32 PointInLoop(double X, double Y, const TArray<double>& XY, double TolB)
		{
			const int32 N = XY.Num() / 2;
			bool bInside = false;
			for (int32 I = 0, J = N - 1; I < N; J = I++)
			{
				const double xi = XY[2 * I], yi = XY[2 * I + 1], xj = XY[2 * J], yj = XY[2 * J + 1];
				const double ex = xi - xj, ey = yi - yj, l2 = ex * ex + ey * ey;
				double T = l2 > 0 ? ((X - xj) * ex + (Y - yj) * ey) / l2 : 0;
				T = FMath::Clamp(T, 0.0, 1.0);
				const double dx = xj + ex * T - X, dy = yj + ey * T - Y;
				if (dx * dx + dy * dy <= TolB * TolB) return -1;
				if (((yi > Y) != (yj > Y)) && (X < (xj - xi) * (Y - yi) / (yj - yi) + xi)) bInside = !bInside;
			}
			return bInside ? 1 : 0;
		}

		double BoxOverlapVolume(const double* A, const double* B)
		{
			double V = 1;
			for (int32 K = 0; K < 3; ++K)
			{
				const double Lo = FMath::Max(A[K], B[K]), Hi = FMath::Min(A[K + 3], B[K + 3]);
				if (Hi <= Lo) return 0;
				V *= Hi - Lo;
			}
			return V;
		}

		bool Invert3(const double* M, double* Out)
		{
			const double a = M[0], b = M[1], c = M[2], d = M[3], e = M[4], f = M[5], g = M[6], h = M[7], i = M[8];
			const double A0 = e * i - f * h, B0 = -(d * i - f * g), C0 = d * h - e * g;
			const double Det = a * A0 + b * B0 + c * C0;
			if (!(FMath::Abs(Det) > 1e-18)) return false;
			const double Id = 1 / Det;
			Out[0] = A0 * Id; Out[1] = -(b * i - c * h) * Id; Out[2] = (b * f - c * e) * Id;
			Out[3] = B0 * Id; Out[4] = (a * i - c * g) * Id; Out[5] = -(a * f - c * d) * Id;
			Out[6] = C0 * Id; Out[7] = -(a * h - b * g) * Id; Out[8] = (a * e - b * d) * Id;
			return true;
		}

		struct FPoint { double X, Y, Z; int32 Type; int32 Idx; }; // Type 0: original vertex, 1: pool vertex

		FVector3d AnyPerpendicularPublic(const FVector3d& N)
		{
			// Gram-Schmidt against the coordinate axis least aligned with n
			const FVector3d A = FMath::Abs(N.X) < 0.9 ? FVector3d(1, 0, 0) : FVector3d(0, 1, 0);
			const FVector3d U = A - N * FVector3d::DotProduct(A, N);
			const double L = U.Length();
			return L > 0 ? U / L : FVector3d(1, 0, 0);
		}

		void DominantMatrix(const TArray<FAff>& Pal, const float* J, const float* Wt, FAff& Out)
		{
			int32 Best = 0;
			for (int32 K = 1; K < 4; ++K) if (Wt[K] > Wt[Best]) Best = K;
			Out = Pal[(int32)J[Best]];
		}
	}

	// =================================================================== slicing
	static bool SliceCore(const FSlMesh& Mesh, const FVector3d& PlaneN, double PlaneD, const FSliceOptions& Opts,
		const TArray<float>& P, const TArray<float>& NR, const TArray<float>& TG, const FSkinOptions* Skin, FSliceResult& Out)
	{
		const double TStart = NowMs();
		const FMeshCache& C = *Mesh.Cache;
		const int32 n = Mesh.VertexCount;
		const TArray<uint32>& Idx = Mesh.Indices;
		const TArray<int32>& WeldId = C.WeldId;
		const TArray<int32>& Rep = C.Rep;
		const int32 W = C.WeldCount;
		const double NLen = PlaneN.Length();
		if (!(NLen > 0)) return false;
		const double nx = PlaneN.X / NLen, ny = PlaneN.Y / NLen, nz = PlaneN.Z / NLen;
		const double d = PlaneD / NLen;
		const double Diag = FMath::Max(C.Bounds.Diag, 1e-6);
		const double Eps = Opts.EpsRatio * Diag;
		const double GapTol = FMath::Max(0.0, Opts.GapRatio) * Diag;
		const double CapUV = Opts.CapUVScale;
		const double Margin = Eps + 2 * C.WeldTol + 1e-12;
		const bool bSkinned = Mesh.IsSkinned();
		TArray<int32> Names = { A_Pos, A_Nrm, A_Tan, A_UV, A_Col, A_Orco };
		if (bSkinned) { Names.Add(A_Jnt); Names.Add(A_Wgt); }

		// --- 6. cluster culling: whole clusters on one side skip per-triangle work
		TArray<double> CBLocal;
		const TArray<double>* CB = &C.ClusterBounds;
		if (&P != &Mesh.A[A_Pos]) { ComputeClusterBoundsInto(P, Idx, C, CBLocal); CB = &CBLocal; }
		const int32 K = C.ClusterStart.Num();
		TArray<int8> ClusterSide; ClusterSide.SetNumUninitialized(K);
		bool bAnyNeg = false, bAnyPos = false;
		int32 Skipped = 0;
		for (int32 k = 0; k < K; ++k)
		{
			const double* B = &(*CB)[6 * k];
			const double cx = (B[0] + B[3]) * 0.5, cy = (B[1] + B[4]) * 0.5, cz = (B[2] + B[5]) * 0.5;
			const double ex = (B[3] - B[0]) * 0.5, ey = (B[4] - B[1]) * 0.5, ez = (B[5] - B[2]) * 0.5;
			const double dc = nx * cx + ny * cy + nz * cz - d;
			const double r = FMath::Abs(nx) * ex + FMath::Abs(ny) * ey + FMath::Abs(nz) * ez;
			if (dc - r > Margin) { ClusterSide[k] = POS; bAnyPos = true; ++Skipped; }
			else if (dc + r < -Margin) { ClusterSide[k] = NEG; bAnyNeg = true; ++Skipped; }
			else { ClusterSide[k] = -1; bAnyNeg = true; bAnyPos = true; }
		}
		if (!(bAnyNeg && bAnyPos)) return false;

		// --- signed distances per weld group (canonical representative position)
		TArray<double> SW; SW.SetNumUninitialized(W);
		TArray<uint8> SK; SK.SetNumZeroed(W);
		auto Cls = [&](int32 w) -> int32
		{
			if (!SK[w])
			{
				const int32 r = Rep[w] * 3;
				SW[w] = nx * P[r] + ny * P[r + 1] + nz * P[r + 2] - d;
				SK[w] = 1;
			}
			const double s = SW[w];
			return s > Eps ? 1 : (s < -Eps ? -1 : 0);
		};

		const TArray<uint8> OpenFlags = IslandOpenFlags(C, P, GapTol);
		const TArray<float>* Src[A_Count];
		for (int32 a = 0; a < A_Count; ++a) Src[a] = &Mesh.A[a];
		Src[A_Pos] = &P; Src[A_Nrm] = &NR; Src[A_Tan] = &TG;

		struct FSideB { TArray<int32> Map; TArray<int32> Refs, Tris, Mats; TArray<uint8> Cap; };
		FSideB SideB[2];
		auto Vtx = [](FSideB& B, int32 Ref) -> int32
		{
			if (Ref >= B.Map.Num()) { const int32 Old = B.Map.Num(); B.Map.SetNumUninitialized(FMath::Max(Ref + 1, Old * 2 + 64)); for (int32 I = Old; I < B.Map.Num(); ++I) B.Map[I] = -1; }
			int32& I = B.Map[Ref];
			if (I < 0) { I = B.Refs.Num(); B.Refs.Add(Ref); }
			return I;
		};

		// new (edge) vertices, shared by both sides
		int32 PoolCount = 0;
		TArray<float> Pool[A_Count];
		TArray<int32> PoolKey;
		TMap<int64, int32> PoolMap;
		TMap<int64, int32> EdgePointMap;
		int32 EdgePointCount = 0;
		// cut points: id < W -> on-plane weld group; id >= W -> edge intersection
		TMap<int32, FPoint> Points;
		TArray<int32> SegA, SegB, SegMat;
		TSet<int64> SegSeen;
		TMap<int32, int32> PointMat;
		int32 SplitCount = 0;

		// spatial hash of cut points: geometrically coincident cut points get one id, so degenerate
		// source triangles cannot leave zero-length gaps in the cap outline
		const double MergeTol = 1e-6 * Diag, Cell = 2 * MergeTol;
		TMap<FIntVector, TArray<int32>> Grid;
		TArray<FVector3d> GridPos; TArray<int32> GridPid;
		auto CellOf = [Cell](double X, double Y, double Z)
		{
			return FIntVector((int32)FMath::FloorToDouble(X / Cell), (int32)FMath::FloorToDouble(Y / Cell), (int32)FMath::FloorToDouble(Z / Cell));
		};
		auto GridAdd = [&](int32 Pid, double X, double Y, double Z)
		{
			const int32 E = GridPos.Add(FVector3d(X, Y, Z)); GridPid.Add(Pid);
			Grid.FindOrAdd(CellOf(X, Y, Z)).Add(E);
		};
		auto GridFind = [&](double X, double Y, double Z) -> int32
		{
			const FIntVector Ci = CellOf(X, Y, Z);
			int32 Best = -1; double Bd = MergeTol * MergeTol;
			for (int32 a = -1; a <= 1; ++a) for (int32 b = -1; b <= 1; ++b) for (int32 e = -1; e <= 1; ++e)
			{
				const TArray<int32>* L = Grid.Find(Ci + FIntVector(a, b, e));
				if (!L) continue;
				for (int32 E : *L)
				{
					const double Dd = (GridPos[E] - FVector3d(X, Y, Z)).SquaredLength();
					if (Dd <= Bd) { Bd = Dd; Best = GridPid[E]; }
				}
			}
			return Best;
		};

		auto VertexPoint = [&](int32 V) -> int32
		{
			const int32 w = WeldId[V];
			if (!Points.Contains(w))
			{
				const int32 r = Rep[w] * 3;
				Points.Add(w, { P[r], P[r + 1], P[r + 2], 0, V });
			}
			return w;
		};
		auto AddSegment = [&](int32 A, int32 B, int32 Mat, int32 Island)
		{
			if (A == B) return;
			if (Island >= 0 && OpenFlags[Island]) return;
			const int64 Key = A < B ? ((int64)A << 32) | (uint32)B : ((int64)B << 32) | (uint32)A;
			bool bAlready = false;
			SegSeen.Add(Key, &bAlready);
			if (bAlready) return;
			SegA.Add(A); SegB.Add(B); SegMat.Add(Mat);
			PointMat.Add(A, Mat); PointMat.Add(B, Mat);
		};

		auto EdgeVertex = [&](int32 Ia, int32 Ib) -> int32
		{
			const int64 Key = Ia < Ib ? (int64)Ia * n + Ib : (int64)Ib * n + Ia;
			if (const int32* Found = PoolMap.Find(Key)) return *Found;
			int32 wl = WeldId[Ia], wh = WeldId[Ib];
			if (wl > wh) Swap(wl, wh);
			Cls(wl); Cls(wh);
			const double sl = SW[wl], sh = SW[wh];
			const double tl = sl / (sl - sh);
			const int32 rl = Rep[wl] * 3, rh = Rep[wh] * 3;
			const double px = P[rl] + (P[rh] - P[rl]) * tl;
			const double py = P[rl + 1] + (P[rh + 1] - P[rl + 1]) * tl;
			const double pz = P[rl + 2] + (P[rh + 2] - P[rl + 2]) * tl;
			const double t = WeldId[Ia] == wl ? tl : 1 - tl; // parameter along Ia -> Ib
			const int32 Id = PoolCount++;
			PoolMap.Add(Key, Id);
			for (int32 Nm : Names)
			{
				TArray<float>& Dst = Pool[Nm];
				const TArray<float>& Arr = *Src[Nm];
				if (Nm == A_Pos) { Dst.Add(px); Dst.Add(py); Dst.Add(pz); }
				else if (Nm == A_Nrm || Nm == A_Tan)
				{
					const int32 St = AttrSize[Nm];
					double x = Arr[St * Ia] + (Arr[St * Ib] - Arr[St * Ia]) * t;
					double y = Arr[St * Ia + 1] + (Arr[St * Ib + 1] - Arr[St * Ia + 1]) * t;
					double z = Arr[St * Ia + 2] + (Arr[St * Ib + 2] - Arr[St * Ia + 2]) * t;
					const double l = FMath::Sqrt(x * x + y * y + z * z);
					if (l > 1e-12) { x /= l; y /= l; z /= l; }
					else { x = Arr[St * Ia]; y = Arr[St * Ia + 1]; z = Arr[St * Ia + 2]; }
					Dst.Add(x); Dst.Add(y); Dst.Add(z);
					if (Nm == A_Tan) Dst.Add(t < 0.5 ? Arr[St * Ia + 3] : Arr[St * Ib + 3]);
				}
				else if (Nm == A_Jnt) { /* filled together with weights */ }
				else if (Nm == A_Wgt) MergeWeights(Mesh.A[A_Jnt].GetData(), Mesh.A[A_Wgt].GetData(), Ia, Ib, t, Pool[A_Jnt], Dst);
				else
				{
					const int32 Sz = AttrSize[Nm];
					for (int32 k = 0; k < Sz; ++k) Dst.Add(Arr[Sz * Ia + k] + (Arr[Sz * Ib + k] - Arr[Sz * Ia + k]) * t);
				}
			}
			const int64 Ek = (int64)wl * W + wh;
			int32 Pid;
			if (const int32* Ep = EdgePointMap.Find(Ek)) Pid = *Ep;
			else
			{
				Pid = GridFind(px, py, pz);
				if (Pid < 0)
				{
					Pid = W + EdgePointCount++;
					Points.Add(Pid, { px, py, pz, 1, Id });
					GridAdd(Pid, px, py, pz);
				}
				EdgePointMap.Add(Ek, Pid);
			}
			PoolKey.Add(Pid);
			return Id;
		};

		// key of a split-stage vertex ref (original vertex or edge vertex); cap refs are never degenerate
		auto SplitKey = [&](int32 Ref) -> int64 { return Ref < n ? WeldId[Ref] : (Ref - n < PoolKey.Num() ? PoolKey[Ref - n] : -1 - (int64)Ref); };
		auto Emit = [&](int32 Side, int32 Ra, int32 Rb, int32 Rc, int32 Mat, bool bCap)
		{
			if (!bCap)
			{
				// coincident cut points share one id; triangles collapsed by that merge are dropped
				const int64 Ka = SplitKey(Ra), Kb = SplitKey(Rb), Kc = SplitKey(Rc);
				if (Ka == Kb || Kb == Kc || Ka == Kc) return;
			}
			FSideB& B = SideB[Side];
			B.Tris.Add(Vtx(B, Ra)); B.Tris.Add(Vtx(B, Rb)); B.Tris.Add(Vtx(B, Rc));
			B.Mats.Add(Mat);
			B.Cap.Add(bCap ? 1 : 0);
		};

		struct FOnPlane { int32 Neg = 0, Pos = 0, Va, Vb, Mat, Island; };
		TMap<int64, FOnPlane> OnPlane;
		auto RegisterEdge = [&](int32 Side, int32 Va, int32 Vb, int32 Mat, int32 Island)
		{
			const int64 Wa = WeldId[Va], Wb = WeldId[Vb];
			const int64 Key = Wa < Wb ? Wa * W + Wb : Wb * W + Wa;
			FOnPlane* E = OnPlane.Find(Key);
			if (!E) { FOnPlane NewE; NewE.Va = Va; NewE.Vb = Vb; NewE.Mat = Mat; NewE.Island = Island; E = &OnPlane.Add(Key, NewE); }
			if (Side == NEG) E->Neg++; else E->Pos++;
		};

		// on-plane vertices are canonical cut points: nearby edge points snap onto them
		for (int32 w = 0; w < W; ++w)
		{
			if (Cls(w) != 0) continue;
			const int32 r = Rep[w] * 3;
			Points.Add(w, { P[r], P[r + 1], P[r + 2], 0, Rep[w] });
			GridAdd(w, P[r], P[r + 1], P[r + 2]);
		}

		// --- 1. classify and split triangles
		for (int32 k = 0; k < K; ++k)
		{
			const int32 Fixed = ClusterSide[k];
			for (uint32 q = C.ClusterStart[k], qe = C.ClusterStart[k] + C.ClusterCount[k]; q < qe; ++q)
			{
				const int32 t = C.ClusterOrder[q];
				const int32 i0 = Idx[3 * t], i1 = Idx[3 * t + 1], i2 = Idx[3 * t + 2];
				const int32 w0 = WeldId[i0], w1 = WeldId[i1], w2 = WeldId[i2];
				if (w0 == w1 || w1 == w2 || w0 == w2) continue; // degenerate input triangle
				const int32 Mat = Mesh.TriMaterial[t];
				if (Fixed >= 0) { Emit(Fixed, i0, i1, i2, Mat, false); continue; }
				const int32 Island = C.TriIsland[t];
				const int32 c0 = Cls(w0), c1 = Cls(w1), c2 = Cls(w2);
				const int32 NPos = (c0 > 0) + (c1 > 0) + (c2 > 0);
				const int32 NNeg = (c0 < 0) + (c1 < 0) + (c2 < 0);
				if (NPos == 0 && NNeg == 0)
				{
					// coplanar with the cut: belongs to the side its front points away from
					const int32 a = 3 * i0, b = 3 * i1, e = 3 * i2;
					const double e1x = P[b] - P[a], e1y = P[b + 1] - P[a + 1], e1z = P[b + 2] - P[a + 2];
					const double e2x = P[e] - P[a], e2y = P[e + 1] - P[a + 1], e2z = P[e + 2] - P[a + 2];
					const double Fn = (e1y * e2z - e1z * e2y) * nx + (e1z * e2x - e1x * e2z) * ny + (e1x * e2y - e1y * e2x) * nz;
					const int32 Side = Fn > 0 ? NEG : POS;
					Emit(Side, i0, i1, i2, Mat, false);
					RegisterEdge(Side, i0, i1, Mat, Island);
					RegisterEdge(Side, i1, i2, Mat, Island);
					RegisterEdge(Side, i2, i0, Mat, Island);
					continue;
				}
				if (NNeg == 0 || NPos == 0)
				{
					const int32 Side = NNeg == 0 ? POS : NEG;
					Emit(Side, i0, i1, i2, Mat, false);
					if (c0 == 0 && c1 == 0) RegisterEdge(Side, i0, i1, Mat, Island);
					if (c1 == 0 && c2 == 0) RegisterEdge(Side, i1, i2, Mat, Island);
					if (c2 == 0 && c0 == 0) RegisterEdge(Side, i2, i0, Mat, Island);
					continue;
				}
				++SplitCount;
				const int32 Iv[3] = { i0, i1, i2 }, Sv[3] = { c0, c1, c2 };
				const int32 Zeros = (c0 == 0) + (c1 == 0) + (c2 == 0);
				if (Zeros == 1)
				{
					const int32 r = c0 == 0 ? 0 : (c1 == 0 ? 1 : 2);
					const int32 z = Iv[r], a = Iv[(r + 1) % 3], b = Iv[(r + 2) % 3];
					const int32 E = EdgeVertex(a, b);
					const int32 SideA = Sv[(r + 1) % 3] > 0 ? POS : NEG;
					Emit(SideA, z, a, n + E, Mat, false);
					Emit(1 - SideA, z, n + E, b, Mat, false);
					AddSegment(VertexPoint(z), PoolKey[E], Mat, Island);
				}
				else
				{
					const int32 r = c0 == c1 ? 2 : (c0 == c2 ? 1 : 0); // the lone vertex
					const int32 l = Iv[r], a = Iv[(r + 1) % 3], b = Iv[(r + 2) % 3];
					const int32 E1 = EdgeVertex(l, a), E2 = EdgeVertex(l, b);
					const int32 SideL = Sv[r] > 0 ? POS : NEG, SideO = 1 - SideL;
					Emit(SideL, l, n + E1, n + E2, Mat, false);
					const TArray<float>& Pe = Pool[A_Pos];
					const int32 o1 = 3 * E1, o2 = 3 * E2;
					const double d1 = FMath::Square(Pe[o1] - P[3 * b]) + FMath::Square(Pe[o1 + 1] - P[3 * b + 1]) + FMath::Square(Pe[o1 + 2] - P[3 * b + 2]);
					const double d2 = FMath::Square(Pe[o2] - P[3 * a]) + FMath::Square(Pe[o2 + 1] - P[3 * a + 1]) + FMath::Square(Pe[o2 + 2] - P[3 * a + 2]);
					if (d1 <= d2) { Emit(SideO, n + E1, a, b, Mat, false); Emit(SideO, n + E1, b, n + E2, Mat, false); }
					else { Emit(SideO, a, b, n + E2, Mat, false); Emit(SideO, a, n + E2, n + E1, Mat, false); }
					AddSegment(PoolKey[E1], PoolKey[E2], Mat, Island);
				}
			}
		}
		// edges lying in the plane separate the sides only where their two faces disagree
		for (const TPair<int64, FOnPlane>& It : OnPlane)
		{
			const FOnPlane& E = It.Value;
			if (E.Neg > 0 && E.Pos > 0) AddSegment(VertexPoint(E.Va), VertexPoint(E.Vb), E.Mat, E.Island);
		}
		if (SideB[NEG].Tris.Num() == 0 || SideB[POS].Tris.Num() == 0) return false;
		Out.Stats.MsSplit = NowMs() - TStart;

		// --- 3. endcaps: loops, nesting, triangulation
		const double TLoops = NowMs();
		auto PointPos = [&Points](int32 Pid) { const FPoint& Pt = Points.FindChecked(Pid); return FVector3d(Pt.X, Pt.Y, Pt.Z); };
		const FLoopResult LR = BuildLoops(SegA, SegB, PointPos, GapTol);
		Out.Stats.MsLoops = NowMs() - TLoops;

		const double TCaps = NowMs();
		const FVector3d Nn(nx, ny, nz);
		const FVector3d U = AnyPerpendicularPublic(Nn);
		const FVector3d V = FVector3d::CrossProduct(Nn, U);
		const double DupTol = 1e-9 * Diag, MinArea = 1e-12 * Diag * Diag, TolB = 1e-7 * Diag;
		struct FLoop { TArray<int32> Pids; TArray<double> XY; double Area, Abs; double Box[4]; int32 Depth = 0, Parent = -1; };
		TArray<FLoop> Loops;
		for (const TArray<int32>& Raw : LR.Loops)
		{
			FLoop L;
			for (int32 Pid : Raw)
			{
				const FPoint& Pt = Points.FindChecked(Pid);
				const double x = Pt.X * U.X + Pt.Y * U.Y + Pt.Z * U.Z, y = Pt.X * V.X + Pt.Y * V.Y + Pt.Z * V.Z;
				const int32 Ln = L.XY.Num();
				if (Ln >= 2 && FMath::Abs(L.XY[Ln - 2] - x) <= DupTol && FMath::Abs(L.XY[Ln - 1] - y) <= DupTol) continue;
				L.Pids.Add(Pid); L.XY.Add(x); L.XY.Add(y);
			}
			while (L.Pids.Num() >= 2 && FMath::Abs(L.XY[0] - L.XY[L.XY.Num() - 2]) <= DupTol && FMath::Abs(L.XY[1] - L.XY.Last()) <= DupTol)
			{
				L.Pids.Pop(); L.XY.Pop(); L.XY.Pop();
			}
			if (L.Pids.Num() < 3) continue;
			double Ar = 0, x0 = DBL_MAX, y0 = DBL_MAX, x1 = -DBL_MAX, y1 = -DBL_MAX;
			const int32 M2 = L.Pids.Num();
			for (int32 i = 0, j = M2 - 1; i < M2; j = i++)
			{
				Ar += L.XY[2 * j] * L.XY[2 * i + 1] - L.XY[2 * i] * L.XY[2 * j + 1];
				x0 = FMath::Min(x0, L.XY[2 * i]); x1 = FMath::Max(x1, L.XY[2 * i]);
				y0 = FMath::Min(y0, L.XY[2 * i + 1]); y1 = FMath::Max(y1, L.XY[2 * i + 1]);
			}
			Ar *= 0.5;
			if (!(FMath::Abs(Ar) > MinArea)) continue;
			L.Area = Ar; L.Abs = FMath::Abs(Ar);
			L.Box[0] = x0; L.Box[1] = y0; L.Box[2] = x1; L.Box[3] = y1;
			Loops.Add(MoveTemp(L));
		}
		// nesting: depth = number of strictly larger loops containing this one
		auto Contains = [TolB](const FLoop& Outer, const FLoop& Inner) -> bool
		{
			const double* Bo = Outer.Box; const double* Bi = Inner.Box;
			if (Bi[0] < Bo[0] - TolB || Bi[1] < Bo[1] - TolB || Bi[2] > Bo[2] + TolB || Bi[3] > Bo[3] + TolB) return false;
			for (int32 q = 0; q < Inner.Pids.Num(); ++q)
			{
				const int32 R = PointInLoop(Inner.XY[2 * q], Inner.XY[2 * q + 1], Outer.XY, TolB);
				if (R == -1) continue;
				return R == 1;
			}
			return false;
		};
		for (int32 i = 0; i < Loops.Num(); ++i)
		{
			double ParentArea = DBL_MAX;
			for (int32 j = 0; j < Loops.Num(); ++j)
			{
				if (i == j || !(Loops[j].Abs > Loops[i].Abs)) continue;
				if (Contains(Loops[j], Loops[i]))
				{
					Loops[i].Depth++;
					if (Loops[j].Abs < ParentArea) { ParentArea = Loops[j].Abs; Loops[i].Parent = j; }
				}
			}
		}
		TArray<int32> CapPid; TArray<uint8> CapSide;
		const int32 CapBase = n + PoolCount;
		int32 CapTris = 0, Holes = 0;
		for (int32 i = 0; i < Loops.Num(); ++i)
		{
			const FLoop& L = Loops[i];
			const bool bHole = L.Depth % 2 == 1;
			if (bHole) ++Holes;
			TArray<FVector3f>& Dbg = Out.DebugLoops.AddDefaulted_GetRef();
			for (int32 Pid : L.Pids) Dbg.Add(FVector3f(PointPos(Pid)));
			Out.DebugLoopIsHole.Add(bHole);
			if (bHole) continue;
			TArray<double> Data = L.XY;
			TArray<int32> Pids = L.Pids, HoleIdx;
			for (int32 j = 0; j < Loops.Num(); ++j)
			{
				if (Loops[j].Parent != i || Loops[j].Depth % 2 != 1) continue;
				HoleIdx.Add(Pids.Num());
				for (int32 q = 0; q < Loops[j].Pids.Num(); ++q) { Pids.Add(Loops[j].Pids[q]); Data.Add(Loops[j].XY[2 * q]); Data.Add(Loops[j].XY[2 * q + 1]); }
			}
			const TArray<int32> Tri = Triangulate2D(Data, HoleIdx);
			if (Tri.Num() == 0) continue;
			// interior material: majority source material of the outer loop
			TMap<int32, int32> Tally;
			for (int32 Pid : L.Pids) if (const int32* Mm = PointMat.Find(Pid)) Tally.FindOrAdd(*Mm)++;
			int32 SrcMat = 0, BestCnt = -1;
			for (const TPair<int32, int32>& T : Tally) if (T.Value > BestCnt || (T.Value == BestCnt && T.Key < SrcMat)) { BestCnt = T.Value; SrcMat = T.Key; }
			int32 CapMat = SrcMat;
			if (Opts.InteriorOf.IsValidIndex(SrcMat) && Opts.InteriorOf[SrcMat] >= 0) CapMat = Opts.InteriorOf[SrcMat];
			for (int32 Side = 0; Side < 2; ++Side)
			{
				TMap<int32, int32> Local;
				auto RefOf = [&](int32 Vi) -> int32
				{
					if (const int32* R = Local.Find(Vi)) return *R;
					const int32 R = CapBase + CapPid.Num();
					CapPid.Add(Pids[Vi]); CapSide.Add((uint8)Side); Local.Add(Vi, R);
					return R;
				};
				for (int32 q = 0; q + 2 < Tri.Num(); q += 3)
				{
					const int32 a = RefOf(Tri[q]), b = RefOf(Tri[q + 1]), e = RefOf(Tri[q + 2]);
					if (Side == NEG) Emit(NEG, a, b, e, CapMat, true); // front faces +n
					else Emit(POS, a, e, b, CapMat, true);              // front faces -n
				}
			}
			CapTris += Tri.Num() / 3;
		}
		Out.Stats.MsCaps = NowMs() - TCaps;

		// --- vertex data access across the three vertex sources (original / edge / cap)
		auto KeyOf = [&](int32 Ref) -> int64 { return Ref < n ? WeldId[Ref] : (Ref < CapBase ? PoolKey[Ref - n] : CapPid[Ref - CapBase]); };
		auto WriteAttr = [&](int32 Nm, int32 Ref, float* Dst)
		{
			const int32 Sz = AttrSize[Nm];
			if (Ref < n) { const float* S = Src[Nm]->GetData() + Sz * Ref; for (int32 k = 0; k < Sz; ++k) Dst[k] = S[k]; return; }
			if (Ref < CapBase) { const float* S = Pool[Nm].GetData() + Sz * (Ref - n); for (int32 k = 0; k < Sz; ++k) Dst[k] = S[k]; return; }
			const int32 Ci = Ref - CapBase;
			const FPoint& Pt = Points.FindChecked(CapPid[Ci]);
			const double Sgn = CapSide[Ci] == NEG ? 1 : -1;
			switch (Nm)
			{
			case A_Pos: Dst[0] = Pt.X; Dst[1] = Pt.Y; Dst[2] = Pt.Z; return;
			case A_Nrm: Dst[0] = nx * Sgn; Dst[1] = ny * Sgn; Dst[2] = nz * Sgn; return;
			case A_Tan: Dst[0] = U.X; Dst[1] = U.Y; Dst[2] = U.Z; Dst[3] = Sgn; return;
			case A_UV:
				Dst[0] = (Pt.X * U.X + Pt.Y * U.Y + Pt.Z * U.Z) * CapUV;
				Dst[1] = (Pt.X * V.X + Pt.Y * V.Y + Pt.Z * V.Z) * CapUV;
				return;
			case A_Col: Dst[0] = Dst[1] = Dst[2] = Dst[3] = 1; return;
			default:
			{
				// orco / joints / weights inherit from the cut point's source vertex
				const float* S = Pt.Type == 0 ? Src[Nm]->GetData() + Sz * Pt.Idx : Pool[Nm].GetData() + Sz * Pt.Idx;
				for (int32 k = 0; k < Sz; ++k) Dst[k] = S[k];
			}
			}
		};
		auto PosOf = [&](int32 Ref) { float Tmp[3]; WriteAttr(A_Pos, Ref, Tmp); return FVector3d(Tmp[0], Tmp[1], Tmp[2]); };

		// --- 2. fragment separation per side
		const double TSep = NowMs();
		const int64 KeySpace = (int64)W + EdgePointCount;
		TArray<TArray<TArray<int32>>> GroupsBySide;
		for (int32 Side = 0; Side < 2; ++Side)
		{
			FSideB& B = SideB[Side];
			const int32 T = B.Mats.Num();
			FUnionFind UF((int32)KeySpace);
			TArray<int32> VK; VK.SetNumUninitialized(B.Refs.Num());
			for (int32 i = 0; i < B.Refs.Num(); ++i) VK[i] = (int32)KeyOf(B.Refs[i]);
			for (int32 t = 0; t < T; ++t) { UF.Union(VK[B.Tris[3 * t]], VK[B.Tris[3 * t + 1]]); UF.Union(VK[B.Tris[3 * t]], VK[B.Tris[3 * t + 2]]); }
			struct FComp { TArray<int32> Tris; double Vol = 0; double Box[6]; bool bClosed = false, bAccessory = false; TMap<int32, double> SlotW; };
			TArray<FComp> Comps;
			TMap<int32, int32> CompOfRoot;
			for (int32 t = 0; t < T; ++t)
			{
				const int32 R = UF.Find(VK[B.Tris[3 * t]]);
				int32* Ci = CompOfRoot.Find(R);
				if (!Ci) { Ci = &CompOfRoot.Add(R, Comps.Num()); Comps.AddDefaulted(); }
				Comps[*Ci].Tris.Add(t);
			}
			const int32 NC = Comps.Num();
			FUnionFind CUF(NC);
			if (NC > 1)
			{
				// per-component stats: signed volume, bounds, boundary length, accessory flag, bind-slot weights
				TMap<int64, int32> EdgeCnt;
				for (int32 t = 0; t < T; ++t)
				{
					for (int32 e = 0; e < 3; ++e)
					{
						const int64 Ka = VK[B.Tris[3 * t + e]], Kb = VK[B.Tris[3 * t + (e + 1) % 3]];
						if (Ka == Kb) continue;
						EdgeCnt.FindOrAdd(Ka < Kb ? Ka * KeySpace + Kb : Kb * KeySpace + Ka)++;
					}
				}
				for (FComp& Cp : Comps)
				{
					double Vol = 0, BLen = 0; int32 NonCap = 0, Acc = 0;
					Cp.Box[0] = Cp.Box[1] = Cp.Box[2] = DBL_MAX; Cp.Box[3] = Cp.Box[4] = Cp.Box[5] = -DBL_MAX;
					for (int32 t : Cp.Tris)
					{
						const FVector3d Ps[3] = { PosOf(B.Refs[B.Tris[3 * t]]), PosOf(B.Refs[B.Tris[3 * t + 1]]), PosOf(B.Refs[B.Tris[3 * t + 2]]) };
						Vol += FVector3d::DotProduct(Ps[0], FVector3d::CrossProduct(Ps[1], Ps[2])) / 6;
						for (const FVector3d& Q : Ps) for (int32 k = 0; k < 3; ++k) { Cp.Box[k] = FMath::Min(Cp.Box[k], Q[k]); Cp.Box[k + 3] = FMath::Max(Cp.Box[k + 3], Q[k]); }
						for (int32 e = 0; e < 3; ++e)
						{
							const int64 Ka = VK[B.Tris[3 * t + e]], Kb = VK[B.Tris[3 * t + (e + 1) % 3]];
							if (Ka == Kb) continue;
							if (EdgeCnt.FindChecked(Ka < Kb ? Ka * KeySpace + Kb : Kb * KeySpace + Ka) == 1) BLen += (Ps[e] - Ps[(e + 1) % 3]).Length();
						}
						if (!B.Cap[t]) { ++NonCap; if (Opts.AccessoryMaterials.Contains(B.Mats[t])) ++Acc; }
					}
					Cp.Vol = Vol; Cp.bClosed = BLen <= 4 * GapTol + 1e-9;
					Cp.bAccessory = NonCap > 0 && Acc == NonCap;
				}
				if (bSkinned)
				{
					for (FComp& Cp : Comps)
					{
						TSet<int32> Seen;
						for (int32 t : Cp.Tris)
						{
							for (int32 e = 0; e < 3; ++e)
							{
								const int32 Bi = B.Tris[3 * t + e];
								bool bDup = false; Seen.Add(Bi, &bDup);
								if (bDup) continue;
								float JJ[4], WW[4];
								WriteAttr(A_Jnt, B.Refs[Bi], JJ);
								WriteAttr(A_Wgt, B.Refs[Bi], WW);
								for (int32 k = 0; k < 4; ++k) if (WW[k] > 0) Cp.SlotW.FindOrAdd((int32)JJ[k]) += WW[k];
							}
						}
					}
				}
				// cavities: a closed inward-facing shell belongs to the closed solid that encloses it
				if (Opts.bMergeCavities)
				{
					for (int32 i = 0; i < NC; ++i)
					{
						const FComp& Cv = Comps[i];
						if (!(Cv.Vol < 0) || !Cv.bClosed) continue;
						int32 Best = -1; double BestVol = DBL_MAX;
						for (int32 j = 0; j < NC; ++j)
						{
							const FComp& Co = Comps[j];
							if (j == i || !(Co.Vol > 0) || !Co.bClosed) continue;
							bool bInside = true;
							for (int32 k = 0; k < 3; ++k) if (Cv.Box[k] < Co.Box[k] - Eps || Cv.Box[k + 3] > Co.Box[k + 3] + Eps) bInside = false;
							if (!bInside || Co.Vol >= BestVol) continue;
							// parity ray test from one cavity vertex along a fixed skewed direction
							const FVector3d P0 = PosOf(B.Refs[B.Tris[3 * Cv.Tris[0]]]);
							const FVector3d Dir(0.5773502, 0.5774502, 0.5772502);
							int32 Hits = 0;
							for (int32 t : Co.Tris)
							{
								const FVector3d A0 = PosOf(B.Refs[B.Tris[3 * t]]), B0 = PosOf(B.Refs[B.Tris[3 * t + 1]]), C0 = PosOf(B.Refs[B.Tris[3 * t + 2]]);
								const FVector3d E1 = B0 - A0, E2 = C0 - A0;
								const FVector3d Pv = FVector3d::CrossProduct(Dir, E2);
								const double Det = FVector3d::DotProduct(E1, Pv);
								if (FMath::Abs(Det) < 1e-18) continue;
								const double Inv = 1 / Det;
								const FVector3d Tv = P0 - A0;
								const double Uu = FVector3d::DotProduct(Tv, Pv) * Inv;
								if (Uu < 0 || Uu > 1) continue;
								const FVector3d Qv = FVector3d::CrossProduct(Tv, E1);
								const double Vv = FVector3d::DotProduct(Dir, Qv) * Inv;
								if (Vv < 0 || Uu + Vv > 1) continue;
								if (FVector3d::DotProduct(E2, Qv) * Inv > 1e-9) ++Hits;
							}
							if (Hits & 1) { Best = j; BestVol = Co.Vol; }
						}
						if (Best >= 0) CUF.Union(i, Best);
					}
				}
				// accessories (separate helmet/plate geometry) follow the body part they belong to
				for (int32 i = 0; i < NC; ++i)
				{
					const FComp& Ca = Comps[i];
					if (!Ca.bAccessory) continue;
					int32 Best = -1; double BestScore = 0;
					if (bSkinned)
					{
						int32 Dom = -1; double Dw = 0;
						for (const TPair<int32, double>& Sw : Ca.SlotW) if (Sw.Value > Dw) { Dw = Sw.Value; Dom = Sw.Key; }
						for (int32 j = 0; j < NC; ++j)
						{
							if (j == i || Comps[j].bAccessory) continue;
							const double* Wv = Comps[j].SlotW.Find(Dom);
							const double Wj = Wv ? *Wv : 0;
							if (Wj > BestScore) { BestScore = Wj; Best = j; }
						}
					}
					else
					{
						for (int32 j = 0; j < NC; ++j)
						{
							if (j == i || Comps[j].bAccessory) continue;
							const double Ov = BoxOverlapVolume(Ca.Box, Comps[j].Box);
							if (Ov > BestScore) { BestScore = Ov; Best = j; }
						}
					}
					if (Best >= 0) CUF.Union(i, Best);
				}
			}
			if (NC > 1 && Opts.bMergeSeams)
			{
				// shells meeting along a seam: open (non-cut) edges of different components a gap apart
				const double Tol = FMath::Max(GapTol, 1e-3);
				struct FBv { FVector3d P; int32 C; };
				TMap<FIntVector, TArray<FBv>> SeamGrid;
				auto SeamCell = [Tol](const FVector3d& P) { return FIntVector(FMath::FloorToInt(P.X / Tol), FMath::FloorToInt(P.Y / Tol), FMath::FloorToInt(P.Z / Tol)); };
				TMap<int64, int32> EdgeUse;
				for (int32 t = 0; t < T; ++t)
					for (int32 e = 0; e < 3; ++e)
					{
						const int64 Ka = VK[B.Tris[3 * t + e]], Kb = VK[B.Tris[3 * t + (e + 1) % 3]];
						if (Ka != Kb) EdgeUse.FindOrAdd(Ka < Kb ? Ka * KeySpace + Kb : Kb * KeySpace + Ka)++;
					}
				for (int32 Ci = 0; Ci < NC; ++Ci)
				{
					if (Comps[Ci].bAccessory) continue;
					for (int32 t : Comps[Ci].Tris)
					{
						if (B.Cap[t]) continue;
						for (int32 e = 0; e < 3; ++e)
						{
							const int32 Ba = B.Tris[3 * t + e];
							const int64 Ka = VK[Ba], Kb = VK[B.Tris[3 * t + (e + 1) % 3]];
							if (Ka == Kb || EdgeUse.FindChecked(Ka < Kb ? Ka * KeySpace + Kb : Kb * KeySpace + Ka) != 1) continue;
							const FVector3d SeamP = PosOf(B.Refs[Ba]);
							SeamGrid.FindOrAdd(SeamCell(SeamP)).Add({ SeamP, Ci });
						}
					}
				}
				const double Tol2 = Tol * Tol;
				for (const TPair<FIntVector, TArray<FBv>>& G : SeamGrid)
					for (const FBv& Va : G.Value)
						for (int32 dx = -1; dx <= 1; ++dx) for (int32 dy = -1; dy <= 1; ++dy) for (int32 dz = -1; dz <= 1; ++dz)
						{
							const TArray<FBv>* N = SeamGrid.Find(G.Key + FIntVector(dx, dy, dz));
							if (!N) continue;
							for (const FBv& Wb : *N)
								if (Wb.C != Va.C && FVector3d::DistSquared(Va.P, Wb.P) <= Tol2) CUF.Union(Va.C, Wb.C);
						}
			}
			if (NC > 1 && Opts.bMergeOverlapping)
			{
				// parts whose bounds overlap: a crate's planks, a tank's rings, ladder and running gear;
				// on a skinned body only parts that also share a bone (a claw and its hand - never a severed
				// forearm and the leg it hangs beside)
				const double Grow = bSkinned ? GapTol * 0.5 : GapTol;
				for (int32 i = 0; i < NC; ++i)
				{
					if (Comps[i].bAccessory) continue;
					double Bi[6];
					for (int32 k = 0; k < 3; ++k) { Bi[k] = Comps[i].Box[k] - Grow; Bi[k + 3] = Comps[i].Box[k + 3] + Grow; }
					for (int32 j = i + 1; j < NC; ++j)
					{
						if (Comps[j].bAccessory || BoxOverlapVolume(Bi, Comps[j].Box) <= 0) continue;
						bool bShare = !bSkinned;
						for (const TPair<int32, double>& Sw : Comps[i].SlotW)
						{
							if (bShare) break;
							const double* Wj = Comps[j].SlotW.Find(Sw.Key);
							bShare = Wj && *Wj > 0.5 && Sw.Value > 0.5;
						}
						if (bShare) CUF.Union(i, j);
					}
				}
			}
			TArray<TArray<int32>> Groups;
			TMap<int32, int32> GroupOf;
			for (int32 Ci = 0; Ci < NC; ++Ci)
			{
				const int32 R = CUF.Find(Ci);
				int32* G = GroupOf.Find(R);
				if (!G) { G = &GroupOf.Add(R, Groups.Num()); Groups.AddDefaulted(); }
				Groups[*G].Append(Comps[Ci].Tris);
			}
			for (TArray<int32>& G : Groups) G.Sort();
			GroupsBySide.Add(MoveTemp(Groups));
		}
		Out.Stats.MsSeparate = NowMs() - TSep;

		// --- assemble fragment meshes (cut space)
		const double TBuild = NowMs();
		struct FAsm { int32 Side; FSlMesh M; TArray<int64> Keys; TArray<int32> Origin; };
		TArray<FAsm> Assembled;
		for (int32 Side = 0; Side < 2; ++Side)
		{
			FSideB& B = SideB[Side];
			TArray<int32> LMap; LMap.Init(-1, B.Refs.Num());
			for (const TArray<int32>& Tris : GroupsBySide[Side])
			{
				TArray<int32> List;
				for (int32 t : Tris) for (int32 e = 0; e < 3; ++e)
				{
					const int32 Bi = B.Tris[3 * t + e];
					if (LMap[Bi] < 0) { LMap[Bi] = List.Num(); List.Add(Bi); }
				}
				FAsm& Fa = Assembled.AddDefaulted_GetRef();
				Fa.Side = Side;
				const int32 VN = List.Num();
				Fa.M.VertexCount = VN;
				for (int32 Nm : Names) Fa.M.A[Nm].SetNumUninitialized(VN * AttrSize[Nm]);
				Fa.Keys.SetNumUninitialized(VN);
				Fa.Origin.SetNumUninitialized(VN);
				for (int32 v = 0; v < VN; ++v)
				{
					const int32 Ref = B.Refs[List[v]];
					for (int32 Nm : Names) WriteAttr(Nm, Ref, Fa.M.A[Nm].GetData() + v * AttrSize[Nm]);
					Fa.Keys[v] = KeyOf(Ref);
					Fa.Origin[v] = Ref < n ? Ref : -1;
				}
				Fa.M.Indices.SetNumUninitialized(Tris.Num() * 3);
				Fa.M.TriMaterial.SetNumUninitialized(Tris.Num());
				for (int32 q = 0; q < Tris.Num(); ++q)
				{
					const int32 t = Tris[q];
					for (int32 e = 0; e < 3; ++e) Fa.M.Indices[3 * q + e] = LMap[B.Tris[3 * t + e]];
					Fa.M.TriMaterial[q] = (uint16)B.Mats[t];
				}
				for (int32 Bi : List) LMap[Bi] = -1;
			}
		}

		// --- 4/5. per-fragment conversion: skinned anchor vs rigid debris
		int32 AnchorIdx = -1;
		if (Skin && bSkinned && Skin->AnchorBone >= 0)
		{
			TSet<int32> AnchorSlots;
			for (int32 s = 0; s < Skin->Binds.Num(); ++s) if (Skin->Binds[s] == Skin->AnchorBone) AnchorSlots.Add(s);
			double BestW = 0;
			for (int32 i = 0; i < Assembled.Num(); ++i)
			{
				double Wsum = 0;
				const TArray<float>& J = Assembled[i].M.A[A_Jnt];
				const TArray<float>& Wt = Assembled[i].M.A[A_Wgt];
				for (int32 q = 0; q < J.Num(); ++q) if (Wt[q] > 0 && AnchorSlots.Contains((int32)J[q])) Wsum += Wt[q];
				if (Wsum > BestW) { BestW = Wsum; AnchorIdx = i; }
			}
			if (AnchorIdx >= 0 && Skin->RequireBones.Num() > 0)
			{
				// controller rule: the anchor must still own every required bone (e.g. both feet).
				// A bone is owned when it is the dominant influence of at least one vertex.
				const FSlMesh& Fm = Assembled[AnchorIdx].M;
				TSet<int32> Owned;
				for (int32 v = 0; v < Fm.VertexCount; ++v)
				{
					int32 Bk = 0;
					for (int32 k = 1; k < 4; ++k) if (Fm.A[A_Wgt][4 * v + k] > Fm.A[A_Wgt][4 * v + Bk]) Bk = k;
					if (Fm.A[A_Wgt][4 * v + Bk] > 0) Owned.Add(Skin->Binds[(int32)Fm.A[A_Jnt][4 * v + Bk]]);
				}
				for (int32 Rb : Skin->RequireBones) if (!Owned.Contains(Rb)) { AnchorIdx = -1; break; }
			}
		}
		Out.Stats.MsBuild = NowMs() - TBuild;

		const double THull = NowMs();
		Out.Fragments.Reset();
		for (int32 i = 0; i < Assembled.Num(); ++i)
		{
			FAsm& Fa = Assembled[i];
			FFragment& Fr = Out.Fragments.AddDefaulted_GetRef();
			Fr.Side = Fa.Side;
			if (bSkinned && i == AnchorIdx)
			{
				// back to bind space: originals copy their bind data, new vertices are inverse-skinned
				TArray<float>& Pa = Fa.M.A[A_Pos]; TArray<float>& Na = Fa.M.A[A_Nrm]; TArray<float>& Ta = Fa.M.A[A_Tan];
				const TArray<float>& J = Fa.M.A[A_Jnt]; const TArray<float>& Wt = Fa.M.A[A_Wgt];
				FAff M, Mi;
				for (int32 v = 0; v < Fa.M.VertexCount; ++v)
				{
					const int32 o = Fa.Origin[v];
					if (o >= 0)
					{
						for (int32 k = 0; k < 3; ++k) { Pa[3 * v + k] = Mesh.A[A_Pos][3 * o + k]; Na[3 * v + k] = Mesh.A[A_Nrm][3 * o + k]; }
						for (int32 k = 0; k < 4; ++k) Ta[4 * v + k] = Mesh.A[A_Tan][4 * o + k];
						continue;
					}
					BlendMatrix(Skin->Palette, &J[4 * v], &Wt[4 * v], M);
					if (!M.Invert(Mi)) { DominantMatrix(Skin->Palette, &J[4 * v], &Wt[4 * v], M); M.Invert(Mi); Fr.InverseSkinFallbacks++; }
					const FVector3d Pb = Mi.Point(FVector3d(Pa[3 * v], Pa[3 * v + 1], Pa[3 * v + 2]));
					Pa[3 * v] = Pb.X; Pa[3 * v + 1] = Pb.Y; Pa[3 * v + 2] = Pb.Z;
					FVector3d Nb = Mi.Vector(FVector3d(Na[3 * v], Na[3 * v + 1], Na[3 * v + 2]));
					double L = Nb.Length(); if (L <= 0) L = 1;
					Na[3 * v] = Nb.X / L; Na[3 * v + 1] = Nb.Y / L; Na[3 * v + 2] = Nb.Z / L;
					FVector3d Tb = Mi.Vector(FVector3d(Ta[4 * v], Ta[4 * v + 1], Ta[4 * v + 2]));
					L = Tb.Length(); if (L <= 0) L = 1;
					Ta[4 * v] = Tb.X / L; Ta[4 * v + 1] = Tb.Y / L; Ta[4 * v + 2] = Tb.Z / L;
				}
				FTrimmed Tr = TrimSkeleton(Skin->Skeleton, Skin->Binds, Skin->InverseBinds, J, Wt);
				Fa.M.A[A_Jnt] = MoveTemp(Tr.Joints);
				Fr.bSkinned = true;
				Fr.Skeleton = MoveTemp(Tr.Skeleton);
				Fr.Binds = MoveTemp(Tr.Binds);
				Fr.InverseBinds = MoveTemp(Tr.InverseBinds);
				FinalizeCacheFromKeys(Fa.M, Fa.Keys, C.WeldTol);
			}
			else
			{
				// rigid debris, baked in cut (posed) space
				if (bSkinned && Skin && Skin->PrevPalette.Num() == Skin->Palette.Num() && Skin->Dt > 0)
				{
					// finite difference of the skinned pose between the previous and current frame
					TArray<FVector3d> Pts, Vels;
					const int32 Step = FMath::Max(1, Fa.M.VertexCount / 400);
					FAff M;
					for (int32 v = 0; v < Fa.M.VertexCount; v += Step)
					{
						const int32 o = Fa.Origin[v];
						if (o < 0) continue;
						BlendMatrix(Skin->PrevPalette, &Mesh.A[A_Jnt][4 * o], &Mesh.A[A_Wgt][4 * o], M);
						const FVector3d Prev = M.Point(Mesh.Pos(o));
						const FVector3d Cur(Fa.M.A[A_Pos][3 * v], Fa.M.A[A_Pos][3 * v + 1], Fa.M.A[A_Pos][3 * v + 2]);
						Pts.Add(Cur); Vels.Add((Cur - Prev) / Skin->Dt);
					}
					if (Pts.Num() > 0)
					{
						FVector3d Cm = FVector3d::ZeroVector, Vm = FVector3d::ZeroVector;
						for (int32 q = 0; q < Pts.Num(); ++q) { Cm += Pts[q]; Vm += Vels[q]; }
						Cm /= Pts.Num(); Vm /= Pts.Num();
						FVector3d Lm = FVector3d::ZeroVector; double I[9] = { 0 };
						for (int32 q = 0; q < Pts.Num(); ++q)
						{
							const FVector3d R = Pts[q] - Cm, Uv = Vels[q] - Vm;
							Lm += FVector3d::CrossProduct(R, Uv);
							const double Rr = R.SquaredLength();
							for (int32 a = 0; a < 3; ++a) for (int32 b = 0; b < 3; ++b) I[3 * a + b] += (a == b ? Rr : 0) - R[a] * R[b];
						}
						double Ii[9];
						FVector3d Wv = FVector3d::ZeroVector;
						if (Invert3(I, Ii)) Wv = FVector3d(Ii[0] * Lm.X + Ii[1] * Lm.Y + Ii[2] * Lm.Z, Ii[3] * Lm.X + Ii[4] * Lm.Y + Ii[5] * Lm.Z, Ii[6] * Lm.X + Ii[7] * Lm.Y + Ii[8] * Lm.Z);
						const double Wl = Wv.Length();
						if (Wl > 30) Wv *= 30 / Wl; // clamp noisy estimates (rad/s)
						Fr.bHasVelocity = true; Fr.Velocity = Vm; Fr.AngularVelocity = Wv;
					}
				}
				if (bSkinned) { Fa.M.A[A_Jnt].Empty(); Fa.M.A[A_Wgt].Empty(); }
				// hull + mass properties, then re-centre the mesh on its centre of mass
				Fr.Hull = ConvexHull(Fa.M.A[A_Pos]);
				double Vol = 0; FVector3d Com;
				MassProperties(Fr.Hull, Vol, Com);
				if (!(Vol > 0)) { const FBounds Bb = ComputeBounds(Fa.M.A[A_Pos]); Com = (Bb.Min + Bb.Max) * 0.5; Vol = 1e-9; }
				TArray<float>& Pa = Fa.M.A[A_Pos];
				for (int32 v = 0; v + 2 < Pa.Num(); v += 3) { Pa[v] -= Com.X; Pa[v + 1] -= Com.Y; Pa[v + 2] -= Com.Z; }
				for (FVector3f& Hv : Fr.Hull.Verts) Hv -= FVector3f(Com);
				Fr.Com = Com; Fr.Volume = Vol;
				FinalizeCacheFromKeys(Fa.M, Fa.Keys, C.WeldTol);
			}
			Fr.Mesh = MoveTemp(Fa.M);
		}
		Out.Stats.MsHull = NowMs() - THull;
		Out.AnchorIndex = AnchorIdx;
		Out.Stats.TrisIn = Mesh.TriCount();
		Out.Stats.TrisOut = 0;
		for (const FFragment& F : Out.Fragments) Out.Stats.TrisOut += F.Mesh.TriCount();
		Out.Stats.SplitTris = SplitCount; Out.Stats.ClustersSkipped = Skipped; Out.Stats.Clusters = K;
		Out.Stats.Segments = SegA.Num(); Out.Stats.Loops = Loops.Num(); Out.Stats.Holes = Holes;
		Out.Stats.OpenChains = LR.Open.Num(); Out.Stats.Repaired = LR.Repaired; Out.Stats.CapTris = CapTris;
		Out.Stats.Fragments = Out.Fragments.Num();
		Out.PlaneN = Nn; Out.PlaneD = d;
		Out.Stats.MsTotal = NowMs() - TStart;
		return true;
	}

	bool Slice(const FSlMesh& Mesh, const FVector3d& N, double D, const FSliceOptions& Opts, FSliceResult& Out)
	{
		Out = FSliceResult();
		if (!Mesh.Cache.IsValid() || Mesh.TriCount() == 0) return false;
		const double T0 = NowMs();
		const bool bUseSkin = Opts.bHasSkin && Mesh.IsSkinned();
		bool bOk;
		if (bUseSkin)
		{
			TArray<float> P, NR, TG;
			SkinAttributes(Mesh, Opts.Skin.Palette, P, NR, TG);
			const double SkinMs = NowMs() - T0;
			bOk = SliceCore(Mesh, N, D, Opts, P, NR, TG, &Opts.Skin, Out);
			Out.Stats.MsSkin = SkinMs;
			Out.Stats.MsTotal += SkinMs;
		}
		else
		{
			bOk = SliceCore(Mesh, N, D, Opts, Mesh.A[A_Pos], Mesh.A[A_Nrm], Mesh.A[A_Tan], nullptr, Out);
		}
		if (!bOk) { Out = FSliceResult(); return false; }
		return true;
	}
}

namespace Kf
{
	FFragment MakeRigidFragment(FSlMesh&& Mesh)
	{
		FFragment Fr;
		Mesh.A[A_Jnt].Empty(); Mesh.A[A_Wgt].Empty();
		Fr.Hull = ConvexHull(Mesh.A[A_Pos]);
		double Vol = 0; FVector3d Com;
		MassProperties(Fr.Hull, Vol, Com);
		if (!(Vol > 0)) { const FBounds Bb = ComputeBounds(Mesh.A[A_Pos]); Com = (Bb.Min + Bb.Max) * 0.5; Vol = 1e-9; }
		TArray<float>& Pa = Mesh.A[A_Pos];
		for (int32 v = 0; v + 2 < Pa.Num(); v += 3) { Pa[v] -= Com.X; Pa[v + 1] -= Com.Y; Pa[v + 2] -= Com.Z; }
		for (FVector3f& Hv : Fr.Hull.Verts) Hv -= FVector3f(Com);
		Fr.Com = Com; Fr.Volume = Vol;
		Mesh.Cache.Reset();
		PrepareMesh(Mesh);
		Fr.Mesh = MoveTemp(Mesh);
		return Fr;
	}
}
