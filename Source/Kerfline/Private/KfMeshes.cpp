// Kerfline - procedural content (port of js/meshes.js, adapted to Unreal space and this game).
#include "KfMeshes.h"

namespace KfMat
{
	static const FInfo GInfos[Count] = {
		{ TEXT("Floor"),       FLinearColor(0.16f, 0.17f, 0.18f), false, -1, false },
		{ TEXT("Wall"),        FLinearColor(0.26f, 0.28f, 0.30f), false, -1, false },
		{ TEXT("Trim"),        FLinearColor(0.55f, 0.36f, 0.05f), false, -1, false },
		{ TEXT("Crate"),       FLinearColor(0.42f, 0.27f, 0.10f), false, CrateIn, false },
		{ TEXT("CrateIn"),     FLinearColor(0.78f, 0.62f, 0.40f), false, -1, false },
		{ TEXT("Barrel"),      FLinearColor(0.07f, 0.20f, 0.33f), false, BarrelIn, false },
		{ TEXT("BarrelIn"),    FLinearColor(0.55f, 0.56f, 0.58f), false, -1, false },
		{ TEXT("Canister"),    FLinearColor(0.62f, 0.62f, 0.64f), false, CanisterIn, false },
		{ TEXT("CanisterIn"),  FLinearColor(0.20f, 1.00f, 0.55f) * 3.f, true, -1, false },
		{ TEXT("HollowSkin"),  FLinearColor(0.40f, 0.42f, 0.46f), false, HollowFlesh, false },
		{ TEXT("HollowFlesh"), FLinearColor(0.32f, 0.02f, 0.04f), false, -1, false },
		{ TEXT("HollowPlate"), FLinearColor(0.10f, 0.10f, 0.12f), false, PlateIn, true },
		{ TEXT("PlateIn"),     FLinearColor(0.50f, 0.50f, 0.52f), false, -1, false },
		{ TEXT("HollowEye"),   FLinearColor(0.10f, 0.85f, 1.00f) * 5.f, true, HollowFlesh, true },
		{ TEXT("Suit"),        FLinearColor(0.50f, 0.34f, 0.08f), false, SuitIn, false },
		{ TEXT("SuitIn"),      FLinearColor(0.30f, 0.30f, 0.30f), false, -1, false },
		{ TEXT("SuitDark"),    FLinearColor(0.10f, 0.10f, 0.11f), false, SuitIn, false },
		{ TEXT("Visor"),       FLinearColor(1.00f, 0.55f, 0.10f) * 3.f, true, -1, false },
		{ TEXT("Gun"),         FLinearColor(0.70f, 0.40f, 0.06f), false, -1, false },
		{ TEXT("GunDark"),     FLinearColor(0.09f, 0.09f, 0.10f), false, -1, false },
		{ TEXT("Beam"),        FLinearColor(0.15f, 1.00f, 0.85f) * 6.f, true, -1, false },
		{ TEXT("Blade"),       FLinearColor(0.70f, 0.72f, 0.76f), false, -1, false },
		{ TEXT("BladeEdge"),   FLinearColor(0.20f, 0.90f, 1.00f) * 4.f, true, -1, false },
		{ TEXT("Grip"),        FLinearColor(0.07f, 0.05f, 0.04f), false, -1, false },
		{ TEXT("MannyA"),      FLinearColor(1.f, 1.f, 1.f), false, SuitIn, false, TEXT("/Game/Characters/Mannequins/Materials/Manny/MI_Manny_01_New.MI_Manny_01_New"), false },
		{ TEXT("MannyB"),      FLinearColor(1.f, 1.f, 1.f), false, SuitIn, false, TEXT("/Game/Characters/Mannequins/Materials/Manny/MI_Manny_02_New.MI_Manny_02_New"), false },
		{ TEXT("HollowA"),     FLinearColor(0.20f, 0.22f, 0.19f), false, HollowFlesh, false, TEXT("/Game/Characters/Mannequins/Materials/Manny/MI_Manny_01_New.MI_Manny_01_New"), true },
		{ TEXT("HollowB"),     FLinearColor(0.30f, 0.11f, 0.07f), false, HollowFlesh, false, TEXT("/Game/Characters/Mannequins/Materials/Manny/MI_Manny_02_New.MI_Manny_02_New"), true },
		{ TEXT("Container"),   FLinearColor(0.42f, 0.10f, 0.05f), false, ContainerIn, false },
		{ TEXT("ContainerIn"), FLinearColor(0.60f, 0.58f, 0.55f), false, -1, false },
		{ TEXT("Tank"),        FLinearColor(0.55f, 0.57f, 0.52f), false, TankIn, false },
		{ TEXT("TankIn"),      FLinearColor(1.00f, 0.45f, 0.08f) * 2.f, true, -1, false },
		{ TEXT("Concrete"),    FLinearColor(0.36f, 0.36f, 0.34f), false, ConcreteIn, false },
		{ TEXT("ConcreteIn"),  FLinearColor(0.52f, 0.50f, 0.46f), false, -1, false },
		// the Reptilian monster pack (/Game/Reptilian_monster, optional): its own materials, flesh inside
		{ TEXT("ReptileBody"), FLinearColor(0.22f, 0.26f, 0.16f), false, HollowFlesh, false, TEXT("/Game/Reptilian_monster/Materials/M_body.M_body"), false },
		{ TEXT("ReptileHead"), FLinearColor(0.22f, 0.26f, 0.16f), false, HollowFlesh, false, TEXT("/Game/Reptilian_monster/Materials/M_head.M_head"), false },
		{ TEXT("ReptileArms"), FLinearColor(0.22f, 0.26f, 0.16f), false, HollowFlesh, false, TEXT("/Game/Reptilian_monster/Materials/M_arms.M_arms"), false },
		{ TEXT("ReptileLegs"), FLinearColor(0.22f, 0.26f, 0.16f), false, HollowFlesh, false, TEXT("/Game/Reptilian_monster/Materials/M_legs.M_legs"), false },
		{ TEXT("ReptileEyes"), FLinearColor(1.00f, 0.60f, 0.10f) * 3.f, true, HollowFlesh, true, TEXT("/Game/Reptilian_monster/Materials/M_eyes.M_eyes"), false },
		// the open character (in the repository, CC0): flesh inside
		{ TEXT("OpenMan"),     FLinearColor(0.62f, 0.55f, 0.50f), false, HollowFlesh, false, TEXT("/Game/Kerfline/Characters/OpenMan/M_OpenMan.M_OpenMan"), false },
		{ TEXT("OpenHollow"),  FLinearColor(0.42f, 0.45f, 0.40f), false, HollowFlesh, false, TEXT("/Game/Kerfline/Characters/OpenMan/MI_OpenHollow.MI_OpenHollow"), false },
	};

	const FInfo& Get(int32 M) { return GInfos[FMath::Clamp(M, 0, (int32)Count - 1)]; }

	TArray<int32> InteriorTable()
	{
		TArray<int32> T;
		for (int32 I = 0; I < Count; ++I) T.Add(GInfos[I].Interior);
		return T;
	}

	TArray<int32> AccessoryList()
	{
		TArray<int32> T;
		for (int32 I = 0; I < Count; ++I) if (GInfos[I].bAccessory) T.Add(I);
		return T;
	}
}

namespace KfMesh
{
	using namespace Kf;

	// --------------------------------------------------------------- humanoid
	static double SegDist(const FVector3d& P, const FVector3d& A, const FVector3d& B)
	{
		const FVector3d Ab = B - A, Ap = P - A;
		const double T = FMath::Clamp(FVector3d::DotProduct(Ap, Ab) / FMath::Max(Ab.SquaredLength(), 1e-12), 0.0, 1.0);
		return (Ap - Ab * T).Length();
	}
	static double SMin(double A, double B, double K)
	{
		const double H = FMath::Clamp(0.5 + 0.5 * (B - A) / K, 0.0, 1.0);
		return B + (A - B) * H - K * H * (1 - H);
	}
	// Proportions are authored in metres, Y up, +X = the character's right, +Z = forward (the
	// browser version's space); G() maps them to Unreal space (cm, X forward, Y right, Z up).
	// The map is a rotation (determinant +1), so triangle winding is preserved.
	static FVector3d G(double X, double Y, double Z) { return FVector3d(Z, X, Y) * 100.0; }

	FHumanoid MakeHumanoid(EHumanoid Kind)
	{
		const bool bHollow = Kind == EHumanoid::Hollow;
		struct FBoneDef { const TCHAR* Name; const TCHAR* Parent; FVector3d J; };
		const TArray<FBoneDef> Defs = {
			{ TEXT("root"), nullptr, G(0, 0, 0) },
			{ TEXT("hips"), TEXT("root"), G(0, 0.92, 0) },
			{ TEXT("spine"), TEXT("hips"), G(0, 1.05, 0) },
			{ TEXT("chest"), TEXT("spine"), G(0, 1.22, 0) },
			{ TEXT("neck"), TEXT("chest"), G(0, 1.45, 0) },
			{ TEXT("head"), TEXT("neck"), G(0, 1.56, 0) },
			{ TEXT("upperarm_R"), TEXT("chest"), G(0.2, 1.40, 0) }, { TEXT("forearm_R"), TEXT("upperarm_R"), G(0.36, 1.14, 0) }, { TEXT("hand_R"), TEXT("forearm_R"), G(0.48, 0.92, 0.02) },
			{ TEXT("upperarm_L"), TEXT("chest"), G(-0.2, 1.40, 0) }, { TEXT("forearm_L"), TEXT("upperarm_L"), G(-0.36, 1.14, 0) }, { TEXT("hand_L"), TEXT("forearm_L"), G(-0.48, 0.92, 0.02) },
			{ TEXT("upperleg_R"), TEXT("hips"), G(0.1, 0.9, 0) }, { TEXT("lowerleg_R"), TEXT("upperleg_R"), G(0.11, 0.5, 0) }, { TEXT("foot_R"), TEXT("lowerleg_R"), G(0.11, 0.09, 0) },
			{ TEXT("upperleg_L"), TEXT("hips"), G(-0.1, 0.9, 0) }, { TEXT("lowerleg_L"), TEXT("upperleg_L"), G(-0.11, 0.5, 0) }, { TEXT("foot_L"), TEXT("lowerleg_L"), G(-0.11, 0.09, 0) },
		};
		FHumanoid H;
		const int32 Bn = Defs.Num();
		for (int32 I = 0; I < Bn; ++I)
		{
			int32 Par = -1;
			if (Defs[I].Parent) for (int32 Q = 0; Q < Bn; ++Q) if (FCString::Strcmp(Defs[Q].Name, Defs[I].Parent) == 0) Par = Q;
			H.Skeleton.Names.Add(FName(Defs[I].Name));
			H.Skeleton.Parents.Add(Par);
			H.Skeleton.RestT.Add(Defs[I].J - (Par >= 0 ? Defs[Par].J : FVector3d::ZeroVector));
			H.Skeleton.RestR.Add(FQuat4d::Identity);
		}
		auto Bone = [&H](const TCHAR* N) { return H.Skeleton.Find(FName(N)); };

		// capsules: bone, a, b, radius (used for both the SDF surface and the skin weights)
		struct FCap { int32 B; FVector3d A, E; double R; };
		const double Torso = bHollow ? 0.84 : 1.12, Limb = bHollow ? 0.82 : 1.15, HeadR = bHollow ? 0.95 : 1.0;
		TArray<FCap> Caps = {
			{ Bone(TEXT("hips")), G(-0.1, 0.93, 0), G(0.1, 0.93, 0), 12.0 * Torso }, { Bone(TEXT("hips")), G(0, 0.92, 0), G(0, 1.02, 0), 13.0 * Torso },
			{ Bone(TEXT("spine")), G(0, 1.02, 0), G(0, 1.2, 0), 15.0 * Torso },
			{ Bone(TEXT("chest")), G(0, 1.2, 0), G(0, 1.36, 0), 16.0 * Torso }, { Bone(TEXT("chest")), G(-0.16, 1.37, 0), G(0.16, 1.37, 0), 8.5 * Torso },
			{ Bone(TEXT("neck")), G(0, 1.45, 0), G(0, 1.56, 0), 5.5 * Limb },
			{ Bone(TEXT("head")), G(0, 1.66, 0), G(0, 1.70, 0), 11.5 * HeadR },
		};
		for (int32 S : { 1, -1 })
		{
			const TCHAR* Sx = S > 0 ? TEXT("_R") : TEXT("_L");
			auto B2 = [&](const TCHAR* Base) { return Bone(*(FString(Base) + Sx)); };
			Caps.Add({ B2(TEXT("upperarm")), G(0.2 * S, 1.4, 0), G(0.36 * S, 1.14, 0), 5.5 * Limb });
			Caps.Add({ B2(TEXT("forearm")), G(0.36 * S, 1.14, 0), G(0.48 * S, 0.92, 0.02), 4.5 * Limb });
			Caps.Add({ B2(TEXT("hand")), G(0.48 * S, 0.92, 0.02), G(0.535 * S, 0.82, 0.03), 4.2 * Limb });
			Caps.Add({ B2(TEXT("upperleg")), G(0.1 * S, 0.9, 0), G(0.11 * S, 0.5, 0), 7.5 * Limb });
			Caps.Add({ B2(TEXT("lowerleg")), G(0.11 * S, 0.5, 0), G(0.11 * S, 0.1, 0), 5.8 * Limb });
			Caps.Add({ B2(TEXT("foot")), G(0.11 * S, 0.07, -0.02), G(0.11 * S, 0.05, 0.13), 4.5 * Limb });
		}
		auto Sdf = [&Caps](const FVector3d& P)
		{
			double D = DBL_MAX;
			for (const FCap& C : Caps)
			{
				const double Di = SegDist(P, C.A, C.E) - C.R;
				D = D == DBL_MAX ? Di : SMin(D, Di, 3.5);
			}
			return D;
		};
		const FNet Net = SurfaceNets(Sdf, FVector3d(-26, -75, -8), FVector3d(32, 75, 190), 2.6);

		// bind slots deliberately ordered differently from skeleton bones (pitfall: bone index != bind index)
		for (int32 S = 0; S < Bn; ++S) H.Binds.Add(Bn - 1 - S);
		auto SlotOfBone = [Bn](int32 B) { return Bn - 1 - B; };
		for (int32 S = 0; S < Bn; ++S) H.InverseBinds.Add(FAff::Translation(-Defs[H.Binds[S]].J));

		struct FWeights { FSkinRef Ref; int32 Dom; };
		auto WeightsFor = [&](const FVector3d& P) -> FWeights
		{
			TMap<int32, double> Per;
			for (const FCap& C : Caps)
			{
				const double De = FMath::Max(0.0, SegDist(P, C.A, C.E) - C.R);
				double* Cur = Per.Find(C.B);
				if (!Cur || De < *Cur) Per.Add(C.B, De);
			}
			double DMin = DBL_MAX;
			for (const TPair<int32, double>& It : Per) DMin = FMath::Min(DMin, It.Value);
			TArray<TPair<int32, double>> List;
			for (const TPair<int32, double>& It : Per) List.Add(TPair<int32, double>(It.Key, FMath::Exp(-(It.Value - DMin) / 2.0)));
			List.Sort([](const TPair<int32, double>& A, const TPair<int32, double>& B) { return A.Value > B.Value || (A.Value == B.Value && A.Key < B.Key); });
			// drop influences under 1% of the strongest one: they only add noise (and bones to keep)
			TArray<TPair<int32, double>> Top;
			for (int32 K = 0; K < FMath::Min(4, List.Num()); ++K) if (List[K].Value > 0.01) Top.Add(List[K]);
			double Sum = 0;
			for (const auto& X : Top) Sum += X.Value;
			FWeights Wt;
			Wt.Ref.W[0] = 0;
			for (int32 K = 0; K < Top.Num(); ++K) { Wt.Ref.J[K] = SlotOfBone(Top[K].Key); Wt.Ref.W[K] = (float)(Top[K].Value / Sum); }
			Wt.Dom = Top[0].Key;
			return Wt;
		};
		auto Gradient = [&Sdf](const FVector3d& P)
		{
			const double Hh = 0.2;
			FVector3d Gr(Sdf(P + FVector3d(Hh, 0, 0)) - Sdf(P - FVector3d(Hh, 0, 0)), Sdf(P + FVector3d(0, Hh, 0)) - Sdf(P - FVector3d(0, Hh, 0)), Sdf(P + FVector3d(0, 0, Hh)) - Sdf(P - FVector3d(0, 0, Hh)));
			return Gr.GetSafeNormal(1e-12, FVector3d(0, 0, 1));
		};

		FBuilder B(true);
		struct FInfoV { FVector3d P, N; double U; FWeights W; int32 Dup = -1; };
		TArray<FInfoV> Info;
		Info.Reserve(Net.Verts.Num());
		for (const FVector3d& P : Net.Verts)
		{
			FInfoV It;
			It.P = P; It.N = Gradient(P); It.W = WeightsFor(P);
			It.U = FMath::Atan2(P.Y, P.X) / (2 * PI) + 0.5;
			B.V(P, It.N, FVector2d(It.U * 3, P.Z / 100.0 * 3), &It.W.Ref);
			Info.Add(It);
		}
		const TSet<int32> Extremities = { Bone(TEXT("hand_L")), Bone(TEXT("hand_R")), Bone(TEXT("foot_L")), Bone(TEXT("foot_R")) };
		const int32 SkinMat = bHollow ? KfMat::HollowSkin : KfMat::Suit;
		const int32 ExtMat = bHollow ? KfMat::HollowSkin : KfMat::SuitDark;
		auto Seamed = [&](int32 V)
		{
			// duplicate a vertex on the far side of the cylindrical UV seam (a real UV seam)
			FInfoV& It = Info[V];
			if (It.Dup < 0) It.Dup = B.V(It.P, It.N, FVector2d((It.U + 1) * 3, It.P.Z / 100.0 * 3), &It.W.Ref);
			return It.Dup;
		};
		auto AddTri = [&](int32 A, int32 Bb, int32 C)
		{
			const int32 Mat = Extremities.Contains(Info[A].W.Dom) ? ExtMat : SkinMat;
			const double U0 = Info[A].U, U1 = Info[Bb].U, U2 = Info[C].U;
			if (FMath::Max3(U0, U1, U2) - FMath::Min3(U0, U1, U2) > 0.5)
			{
				auto Fix = [&](int32 V) { return Info[V].U < 0.5 ? Seamed(V) : V; };
				const int32 Fa = Fix(A), Fb = Fix(Bb), Fc = Fix(C);
				B.T(Fa, Fb, Fc, Mat);
			}
			else B.T(A, Bb, C, Mat);
		};
		for (const FIntVector4& Q : Net.Quads)
		{
			const double D02 = (Info[Q[0]].P - Info[Q[2]].P).Length(), D13 = (Info[Q[1]].P - Info[Q[3]].P).Length();
			if (D02 <= D13) { AddTri(Q[0], Q[1], Q[2]); AddTri(Q[0], Q[2], Q[3]); }
			else { AddTri(Q[0], Q[1], Q[3]); AddTri(Q[1], Q[2], Q[3]); }
		}

		// accessories: separate islands, rigidly weighted to one bone
		auto Rigid = [&](const TCHAR* BoneName) { FSkinRef R; R.J[0] = SlotOfBone(Bone(BoneName)); return R; };
		if (bHollow)
		{
			// armour plates along the outside of each forearm, and a glowing eye slit
			for (int32 S : { 1, -1 })
			{
				const FVector3d A = G(0.36 * S, 1.14, 0), E = G(0.48 * S, 0.92, 0.02);
				const FVector3d Dir = (E - A).GetSafeNormal();
				const FVector3d Out = FVector3d::CrossProduct(Dir, FVector3d(1, 0, 0)).GetSafeNormal() * (S > 0 ? -1.0 : 1.0);
				const FQuat4d Rot = FRotationMatrix44d::MakeFromXZ(Dir, Out).ToQuat();
				const FSkinRef R = Rigid(S > 0 ? TEXT("forearm_R") : TEXT("forearm_L"));
				AddBox(B, (A + E) * 0.5 + Out * (4.5 * Limb + 1.3), FVector3d(10.5, 4.0, 1.1), KfMat::HollowPlate, 1, &R, Rot);
			}
			const FSkinRef Hr = Rigid(TEXT("head"));
			AddBox(B, G(0, 1.685, 0.104), FVector3d(1.2, 4.2, 0.8), KfMat::HollowEye, 1, &Hr);
		}
		else
		{
			const FSkinRef Hr = Rigid(TEXT("head"));
			AddHemiShell(B, G(0, 1.66, 0), 14.8, 12.6, 24, 6, KfMat::SuitDark, Hr);
			AddBox(B, G(0, 1.66, 0.138), FVector3d(1.4, 7.0, 2.0), KfMat::Visor, 1, &Hr);
		}
		H.Mesh = B.Build();
		return H;
	}

	// ------------------------------------------------------------------- props
	FSlMesh MakeCrate(double Size)
	{
		FBuilder B;
		AddBox(B, FVector3d::ZeroVector, FVector3d(Size / 2), KfMat::Crate, 2);
		return B.Build();
	}

	FSlMesh MakeBarrel(double R, double H)
	{
		FBuilder B;
		AddCylinder(B, FVector3d::ZeroVector, R, H, 20, KfMat::Barrel, KfMat::Barrel, 3);
		return B.Build();
	}

	FSlMesh MakeCanister(double R, double H)
	{
		FBuilder B;
		AddCylinder(B, FVector3d::ZeroVector, R, H, 16, KfMat::Canister, KfMat::Canister, 2);
		return B.Build();
	}

	FSlMesh MakeContainer(const FVector3d& Half)
	{
		FBuilder B;
		AddBox(B, FVector3d::ZeroVector, Half, KfMat::Container, 4);
		return B.Build();
	}

	FSlMesh MakeTank(double R, double H)
	{
		FBuilder B;
		AddCylinder(B, FVector3d::ZeroVector, R, H, 32, KfMat::Tank, KfMat::Tank, 6);
		return B.Build();
	}

	FSlMesh MakeSlab(const FVector3d& Half)
	{
		FBuilder B;
		AddBox(B, FVector3d::ZeroVector, Half, KfMat::Concrete, 3);
		return B.Build();
	}

	FSlMesh MakeColumn(double R, double H)
	{
		FBuilder B;
		AddCylinder(B, FVector3d::ZeroVector, R, H, 24, KfMat::Concrete, KfMat::Concrete, 8);
		return B.Build();
	}

	// ------------------------------------------------------------------ weapons
	// Kerf Cutter: +X along the barrel, origin at the grip. Two prongs spread along local Y carry the
	// fan-shaped cutting beam, so the beam plane is the local XY plane.
	FSlMesh MakeKerfCutter()
	{
		FBuilder B;
		AddBox(B, FVector3d(9, 0, 3), FVector3d(12, 3.4, 4.2), KfMat::Gun);
		AddBox(B, FVector3d(-4, 0, 2), FVector3d(3.5, 3.8, 5.0), KfMat::GunDark);
		AddBox(B, FVector3d(-1, 0, -6), FVector3d(2.3, 1.9, 5.5), KfMat::GunDark, 1, nullptr, FQuat4d(FVector3d(0, 1, 0), FMath::DegreesToRadians(-12.0)));
		AddBox(B, FVector3d(9, 0, 8.2), FVector3d(9.5, 1.1, 0.9), KfMat::GunDark);
		for (int32 S : { 1, -1 })
		{
			AddBox(B, FVector3d(25, 4.6 * S, 3), FVector3d(6.5, 0.9, 1.4), KfMat::GunDark);
			AddBox(B, FVector3d(13, 3.6 * S, 3), FVector3d(5.0, 0.3, 0.6), KfMat::Beam); // side vents
		}
		AddBox(B, FVector3d(31.2, 0, 3), FVector3d(0.6, 3.6, 0.5), KfMat::Beam);
		return B.Build();
	}

	// Sword: +X along the blade, origin at the centre of the grip; the edge faces local +Y.
	FSlMesh MakeSword()
	{
		FBuilder B;
		AddBox(B, FVector3d(0, 0, 0), FVector3d(6, 1.4, 1.4), KfMat::Grip);
		AddBox(B, FVector3d(-7.5, 0, 0), FVector3d(1.6, 2.2, 2.2), KfMat::GunDark);
		AddBox(B, FVector3d(7.2, 0, 0), FVector3d(1.2, 2.6, 7.5), KfMat::GunDark);
		AddBox(B, FVector3d(53, 0, 0), FVector3d(45, 0.5, 3.0), KfMat::Blade);
		AddBox(B, FVector3d(53, 0, 3.35), FVector3d(44, 0.35, 0.35), KfMat::BladeEdge);
		AddBox(B, FVector3d(99.5, 0, 0.8), FVector3d(1.5, 0.45, 2.2), KfMat::Blade);
		return B.Build();
	}
}
