// Kerf Slicer - mesh builder, primitives and surface nets.
#include "KfMeshBuilder.h"

namespace KfMesh
{
	using namespace Kf;

	// ------------------------------------------------------------------- builder
	int32 FBuilder::V(const FVector3d& Pos, const FVector3d& Nrm, const FVector2d& Uv, const FSkinRef* Skin)
	{
		const int32 Id = P.Add(Pos);
		N.Add(Nrm); UV.Add(Uv);
		S.Add(Skin ? *Skin : FSkinRef());
		return Id;
	}

	void FBuilder::TAuto(int32 A, int32 B, int32 C, int32 Mat)
	{
		const FVector3d G = FVector3d::CrossProduct(P[B] - P[A], P[C] - P[A]);
		if (FVector3d::DotProduct(G, N[A] + N[B] + N[C]) < 0) T(A, C, B, Mat); else T(A, B, C, Mat);
	}

	void FBuilder::Quad(int32 A, int32 B, int32 C, int32 D, int32 Mat)
	{
		if ((P[A] - P[C]).Length() <= (P[B] - P[D]).Length()) { TAuto(A, B, C, Mat); TAuto(A, C, D, Mat); }
		else { TAuto(A, B, D, Mat); TAuto(B, C, D, Mat); }
	}

	FSlMesh FBuilder::Build() const
	{
		FSlMesh Mesh;
		const int32 Nv = P.Num();
		Mesh.VertexCount = Nv;
		Mesh.A[A_Pos].SetNumUninitialized(Nv * 3);
		Mesh.A[A_Nrm].SetNumUninitialized(Nv * 3);
		Mesh.A[A_UV].SetNumUninitialized(Nv * 2);
		for (int32 V = 0; V < Nv; ++V)
		{
			for (int32 K = 0; K < 3; ++K) { Mesh.A[A_Pos][3 * V + K] = P[V][K]; Mesh.A[A_Nrm][3 * V + K] = N[V][K]; }
			Mesh.A[A_UV][2 * V] = UV[V].X; Mesh.A[A_UV][2 * V + 1] = UV[V].Y;
		}
		if (bSkinned)
		{
			Mesh.A[A_Jnt].SetNumUninitialized(Nv * 4);
			Mesh.A[A_Wgt].SetNumUninitialized(Nv * 4);
			for (int32 V = 0; V < Nv; ++V) for (int32 K = 0; K < 4; ++K) { Mesh.A[A_Jnt][4 * V + K] = S[V].J[K]; Mesh.A[A_Wgt][4 * V + K] = S[V].W[K]; }
		}
		Mesh.Indices.SetNumUninitialized(I.Num());
		for (int32 K = 0; K < I.Num(); ++K) Mesh.Indices[K] = I[K];
		Mesh.TriMaterial = M;
		PrepareMesh(Mesh); // fills tangents/colors/orco, welds, clusters, topology
		return Mesh;
	}

	// ------------------------------------------------------------------- boxes
	// 24-vertex box (seamed: split normals + per-face UVs, welded by position for slicing).
	void AddBox(FBuilder& B, const FVector3d& O, const FVector3d& H, int32 Mat, int32 S, const FSkinRef* Skin, const FQuat4d& Rot)
	{
		static const FVector3d Faces[6][3] = {
			{ FVector3d(1, 0, 0), FVector3d(0, 1, 0), FVector3d(0, 0, 1) }, { FVector3d(-1, 0, 0), FVector3d(0, -1, 0), FVector3d(0, 0, 1) },
			{ FVector3d(0, 1, 0), FVector3d(-1, 0, 0), FVector3d(0, 0, 1) }, { FVector3d(0, -1, 0), FVector3d(1, 0, 0), FVector3d(0, 0, 1) },
			{ FVector3d(0, 0, 1), FVector3d(1, 0, 0), FVector3d(0, 1, 0) }, { FVector3d(0, 0, -1), FVector3d(1, 0, 0), FVector3d(0, -1, 0) },
		};
		S = FMath::Max(1, S);
		for (const auto& F : Faces)
		{
			const FVector3d& Nn = F[0]; const FVector3d& U = F[1]; const FVector3d& Vv = F[2];
			const int32 Base = B.Num();
			const FVector3d Nw = Rot.RotateVector(Nn);
			for (int32 J = 0; J <= S; ++J)
				for (int32 I = 0; I <= S; ++I)
				{
					const double a = 2.0 * I / S - 1, b = 2.0 * J / S - 1;
					const FVector3d Local = (Nn + U * a + Vv * b) * H;
					B.V(O + Rot.RotateVector(Local), Nw, FVector2d((double)I / S, (double)J / S), Skin);
				}
			for (int32 J = 0; J < S; ++J)
				for (int32 I = 0; I < S; ++I)
				{
					const int32 A = Base + J * (S + 1) + I;
					B.TAuto(A, A + 1, A + S + 2, Mat);
					B.TAuto(A, A + S + 2, A + S + 1, Mat);
				}
		}
	}

	// ---------------------------------------------------------------- cylinder (axis Z)
	void AddCylinder(FBuilder& B, const FVector3d& C, double R, double H, int32 Seg, int32 MatSide, int32 MatCap, int32 Rows, const FSkinRef* Skin)
	{
		auto Ang = [Seg](int32 J) { return 2 * PI * (J % Seg) / Seg; };
		TArray<int32> Side;
		for (int32 I = 0; I <= Rows; ++I)
		{
			const double Z = -H / 2 + H * I / Rows;
			for (int32 J = 0; J <= Seg; ++J)
			{
				const double A = Ang(J), Cx = FMath::Cos(A), Sy = FMath::Sin(A);
				Side.Add(B.V(C + FVector3d(R * Cx, R * Sy, Z), FVector3d(Cx, Sy, 0), FVector2d((double)J / Seg, (double)I / Rows), Skin));
			}
		}
		for (int32 I = 0; I < Rows; ++I)
			for (int32 J = 0; J < Seg; ++J)
			{
				const int32 A = Side[I * (Seg + 1) + J], Bb = Side[I * (Seg + 1) + J + 1];
				const int32 Cc = Side[(I + 1) * (Seg + 1) + J + 1], D = Side[(I + 1) * (Seg + 1) + J];
				B.Quad(A, Bb, Cc, D, MatSide);
			}
		for (int32 Top : { 1, -1 })
		{
			const double Z = Top * H / 2;
			const FVector3d Nn(0, 0, Top);
			const int32 Center = B.V(C + FVector3d(0, 0, Z), Nn, FVector2d(0.5, 0.5), Skin);
			TArray<int32> Ring;
			for (int32 J = 0; J < Seg; ++J)
			{
				const double A = Ang(J), X = R * FMath::Cos(A), Y = R * FMath::Sin(A);
				Ring.Add(B.V(C + FVector3d(X, Y, Z), Nn, FVector2d(X / (2 * R) + 0.5, Y / (2 * R) + 0.5), Skin));
			}
			for (int32 J = 0; J < Seg; ++J) B.TAuto(Center, Ring[J], Ring[(J + 1) % Seg], MatCap);
		}
	}

	// ------------------------------------------------- hemispherical shell (closed, opening down)
	void AddHemiShell(FBuilder& B, const FVector3d& C, double R, double Rin, int32 SegU, int32 SegV, int32 Mat, const FSkinRef& Skin)
	{
		TArray<int32> Outer, Inner;
		for (int32 I = 0; I <= SegV; ++I)
		{
			const double Th = (PI / 2) * I / SegV;
			for (int32 J = 0; J <= SegU; ++J)
			{
				const double Ph = 2 * PI * (J % SegU) / SegU;
				const FVector3d Nn(FMath::Sin(Th) * FMath::Cos(Ph), FMath::Sin(Th) * FMath::Sin(Ph), FMath::Cos(Th));
				const FVector2d Uv((double)J / SegU, (double)I / SegV);
				Outer.Add(B.V(C + Nn * R, Nn, Uv, &Skin));
				Inner.Add(B.V(C + Nn * Rin, -Nn, Uv, &Skin));
			}
		}
		for (int32 I = 0; I < SegV; ++I)
			for (int32 J = 0; J < SegU; ++J)
				for (const TArray<int32>* G : { &Outer, &Inner })
				{
					const int32 A = (*G)[I * (SegU + 1) + J], Bb = (*G)[I * (SegU + 1) + J + 1];
					const int32 Cc = (*G)[(I + 1) * (SegU + 1) + J + 1], D = (*G)[(I + 1) * (SegU + 1) + J];
					B.TAuto(A, Bb, Cc, Mat); B.TAuto(A, Cc, D, Mat);
				}
		// rim annulus facing down
		for (int32 J = 0; J < SegU; ++J)
		{
			const double P0 = 2 * PI * J / SegU, P1 = 2 * PI * ((J + 1) % SegU) / SegU;
			auto Pt = [&C](double Rad, double Ph) { return C + FVector3d(Rad * FMath::Cos(Ph), Rad * FMath::Sin(Ph), 0); };
			const FVector3d Nn(0, 0, -1);
			const int32 A = B.V(Pt(R, P0), Nn, FVector2d(0, 0), &Skin), Bb = B.V(Pt(R, P1), Nn, FVector2d(1, 0), &Skin);
			const int32 Cc = B.V(Pt(Rin, P1), Nn, FVector2d(1, 1), &Skin), D = B.V(Pt(Rin, P0), Nn, FVector2d(0, 1), &Skin);
			B.Quad(A, Bb, Cc, D, Mat);
		}
	}

	// ------------------------------------------------------------ surface nets
	static FNet SurfaceNetsOnce(TFunctionRef<double(const FVector3d&)> Sdf, const FVector3d& Min, const FVector3d& Max, double Cell)
	{
		const int32 Nx = FMath::CeilToInt((Max.X - Min.X) / Cell) + 1, Ny = FMath::CeilToInt((Max.Y - Min.Y) / Cell) + 1, Nz = FMath::CeilToInt((Max.Z - Min.Z) / Cell) + 1;
		TArray<float> Val; Val.SetNumUninitialized(Nx * Ny * Nz);
		auto Gi = [Nx, Ny](int32 I, int32 J, int32 K) { return (K * Ny + J) * Nx + I; };
		for (int32 K = 0; K < Nz; ++K) for (int32 J = 0; J < Ny; ++J) for (int32 I = 0; I < Nx; ++I)
			Val[Gi(I, J, K)] = (float)Sdf(Min + FVector3d(I, J, K) * Cell);
		const int32 Cx = Nx - 1, Cy = Ny - 1, Cz = Nz - 1;
		auto Ci = [Cx, Cy](int32 I, int32 J, int32 K) { return (K * Cy + J) * Cx + I; };
		TArray<int32> CellVert; CellVert.Init(-1, Cx * Cy * Cz);
		FNet Net;
		static const int32 Corners[8][3] = { { 0, 0, 0 }, { 1, 0, 0 }, { 0, 1, 0 }, { 1, 1, 0 }, { 0, 0, 1 }, { 1, 0, 1 }, { 0, 1, 1 }, { 1, 1, 1 } };
		static const int32 Edges[12][2] = { { 0, 1 }, { 2, 3 }, { 4, 5 }, { 6, 7 }, { 0, 2 }, { 1, 3 }, { 4, 6 }, { 5, 7 }, { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 } };
		float Cv[8];
		for (int32 K = 0; K < Cz; ++K) for (int32 J = 0; J < Cy; ++J) for (int32 I = 0; I < Cx; ++I)
		{
			int32 Mask = 0;
			for (int32 Q = 0; Q < 8; ++Q)
			{
				Cv[Q] = Val[Gi(I + Corners[Q][0], J + Corners[Q][1], K + Corners[Q][2])];
				if (Cv[Q] < 0) Mask |= 1 << Q;
			}
			if (Mask == 0 || Mask == 255) continue;
			FVector3d Sum = FVector3d::ZeroVector; int32 Cnt = 0;
			for (const auto& E : Edges)
			{
				const int32 A = E[0], Bb = E[1];
				if ((Cv[A] < 0) == (Cv[Bb] < 0)) continue;
				const double T = Cv[A] / (Cv[A] - Cv[Bb]);
				Sum += FVector3d(Corners[A][0] + (Corners[Bb][0] - Corners[A][0]) * T, Corners[A][1] + (Corners[Bb][1] - Corners[A][1]) * T, Corners[A][2] + (Corners[Bb][2] - Corners[A][2]) * T);
				++Cnt;
			}
			CellVert[Ci(I, J, K)] = Net.Verts.Add(Min + (FVector3d(I, J, K) + Sum / Cnt) * Cell);
		}
		auto EmitQuad = [&](int32 C0, int32 C1, int32 C2, int32 C3, int32 Axis, bool bInsideLow)
		{
			int32 Q[4] = { CellVert[C0], CellVert[C1], CellVert[C2], CellVert[C3] };
			if (Q[0] < 0 || Q[1] < 0 || Q[2] < 0 || Q[3] < 0) return;
			const FVector3d Nrm = FVector3d::CrossProduct(Net.Verts[Q[2]] - Net.Verts[Q[0]], Net.Verts[Q[3]] - Net.Verts[Q[1]]);
			const double Want = bInsideLow ? 1 : -1;
			if (Nrm[Axis] * Want < 0) { Swap(Q[0], Q[3]); Swap(Q[1], Q[2]); }
			Net.Quads.Add(FIntVector4(Q[0], Q[1], Q[2], Q[3]));
		};
		for (int32 K = 1; K < Cz; ++K) for (int32 J = 1; J < Cy; ++J) for (int32 I = 0; I < Cx; ++I)
		{
			const bool A = Val[Gi(I, J, K)] < 0, Bb = Val[Gi(I + 1, J, K)] < 0;
			if (A != Bb) EmitQuad(Ci(I, J - 1, K - 1), Ci(I, J, K - 1), Ci(I, J, K), Ci(I, J - 1, K), 0, A);
		}
		for (int32 K = 1; K < Cz; ++K) for (int32 J = 0; J < Cy; ++J) for (int32 I = 1; I < Cx; ++I)
		{
			const bool A = Val[Gi(I, J, K)] < 0, Bb = Val[Gi(I, J + 1, K)] < 0;
			if (A != Bb) EmitQuad(Ci(I - 1, J, K - 1), Ci(I, J, K - 1), Ci(I, J, K), Ci(I - 1, J, K), 1, A);
		}
		for (int32 K = 0; K < Cz; ++K) for (int32 J = 1; J < Cy; ++J) for (int32 I = 1; I < Cx; ++I)
		{
			const bool A = Val[Gi(I, J, K)] < 0, Bb = Val[Gi(I, J, K + 1)] < 0;
			if (A != Bb) EmitQuad(Ci(I - 1, J - 1, K), Ci(I, J - 1, K), Ci(I, J, K), Ci(I - 1, J, K), 2, A);
		}
		return Net;
	}

	static bool QuadsManifold(const TArray<FIntVector4>& Quads)
	{
		TSet<int64> Seen;
		Seen.Reserve(Quads.Num() * 4);
		for (const FIntVector4& Q : Quads)
		{
			for (int32 K = 0; K < 4; ++K)
			{
				bool bDup = false;
				Seen.Add(((int64)Q[K] << 32) | (uint32)Q[(K + 1) % 4], &bDup);
				if (bDup) return false;
			}
		}
		return true;
	}

	FNet SurfaceNets(TFunctionRef<double(const FVector3d&)> Sdf, const FVector3d& Min, const FVector3d& Max, double Cell)
	{
		FNet Net;
		for (int32 Attempt = 0; Attempt < 12; ++Attempt)
		{
			const double O = Attempt * 0.137 * Cell;
			Net = SurfaceNetsOnce(Sdf, Min - FVector3d(O, O * 0.71, O * 0.43), Max, Cell);
			if (QuadsManifold(Net.Quads)) return Net;
		}
		UE_LOG(LogTemp, Error, TEXT("SurfaceNets: no manifold grid offset found"));
		return Net;
	}
}
