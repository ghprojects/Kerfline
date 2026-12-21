// Kerfline - automation tests for the slicing pipeline (ported from the browser suite, js/tests.js).
// Run: UnrealEditor-Cmd Kerfline.uproject -ExecCmds="Automation RunTests Kerfline; Quit" -unattended -NullRHI
#include "Misc/AutomationTest.h"
#include "SlicerCore.h"
#include "KfMeshes.h"
#include "KfBody.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace Kf;

static constexpr EAutomationTestFlags KfTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

namespace KfTest
{
	FSlMesh Box(double Half, int32 Subdiv = 1)
	{
		KfMesh::FBuilder B;
		KfMesh::AddBox(B, FVector3d::ZeroVector, FVector3d(Half), KfMat::Crate, Subdiv);
		return B.Build();
	}

	// closed surface from a signed distance function (negative inside)
	FSlMesh FromSdf(TFunctionRef<double(const FVector3d&)> Sdf, const FVector3d& Min, const FVector3d& Max, double Cell, int32 Mat)
	{
		const KfMesh::FNet Net = KfMesh::SurfaceNets(Sdf, Min, Max, Cell);
		KfMesh::FBuilder B;
		const double H = Cell * 0.05;
		for (const FVector3d& P : Net.Verts)
		{
			const FVector3d G(Sdf(P + FVector3d(H, 0, 0)) - Sdf(P - FVector3d(H, 0, 0)),
				Sdf(P + FVector3d(0, H, 0)) - Sdf(P - FVector3d(0, H, 0)),
				Sdf(P + FVector3d(0, 0, H)) - Sdf(P - FVector3d(0, 0, H)));
			B.V(P, G.GetSafeNormal(), FVector2d(P.X / 100.0, P.Y / 100.0));
		}
		for (const FIntVector4& Q : Net.Quads) B.Quad(Q[0], Q[1], Q[2], Q[3], Mat);
		return B.Build();
	}

	FSlMesh Torus(double R = 40, double r = 14)
	{
		return FromSdf([R, r](const FVector3d& P) { const double Q = FVector2d(P.X, P.Y).Length() - R; return FVector2d(Q, P.Z).Length() - r; },
			FVector3d(-60, -60, -20), FVector3d(60, 60, 20), 3.0, KfMat::Barrel);
	}

	FSlMesh Orb(double R = 40, double Rin = 30)
	{
		return FromSdf([R, Rin](const FVector3d& P) { const double L = P.Length(); return FMath::Max(L - R, Rin - L); },
			FVector3d(-48), FVector3d(48), 2.5, KfMat::Canister);
	}

	FSliceOptions Opts()
	{
		FSliceOptions O;
		O.InteriorOf = KfMat::InteriorTable();
		O.AccessoryMaterials = KfMat::AccessoryList();
		return O;
	}

	double Volume(const FSlMesh& M) { return SignedVolume(M.A[A_Pos], M.Indices); }

	bool AllWatertight(FAutomationTestBase& T, const FSliceResult& R, const TCHAR* What)
	{
		bool bOk = true;
		for (int32 i = 0; i < R.Fragments.Num(); ++i)
		{
			const FWatertight W = WatertightReport(R.Fragments[i].Mesh);
			if (!W.IsWatertight()) { T.AddError(FString::Printf(TEXT("%s: fragment %d not watertight (%s)"), What, i, *W.ToString())); bOk = false; }
			if (Volume(R.Fragments[i].Mesh) <= 0) { T.AddError(FString::Printf(TEXT("%s: fragment %d has non-positive volume"), What, i)); bOk = false; }
		}
		return bOk;
	}

	// a mesh of a rigid fragment is re-centred on its centre of mass; this moves it back
	double FragmentVolume(const FFragment& F) { return Volume(F.Mesh); }

	struct FHumanoidFixture
	{
		KfMesh::FHumanoid H;
		TSharedPtr<FSlMesh, ESPMode::ThreadSafe> Mesh;
		FKfSkinnedBody Rig;
		FHumanoidFixture()
		{
			H = KfMesh::MakeHumanoid(KfMesh::EHumanoid::Hollow);
			Mesh = MakeShared<FSlMesh, ESPMode::ThreadSafe>(H.Mesh);
			Rig.Set(Mesh, H.Skeleton, H.Binds, H.InverseBinds);
		}
		FSliceOptions SkinOpts(bool bFeetRule) const
		{
			FSliceOptions O = Opts();
			O.bHasSkin = true;
			O.Skin.Palette = Rig.Pal;
			O.Skin.PrevPalette = Rig.PrevPal;
			O.Skin.Dt = 1.0 / 60.0;
			O.Skin.AnchorBone = Rig.Bone(TEXT("hips"));
			if (bFeetRule) { O.Skin.RequireBones.Add(Rig.Bone(TEXT("foot_L"))); O.Skin.RequireBones.Add(Rig.Bone(TEXT("foot_R"))); }
			O.Skin.Skeleton = Rig.Skel;
			O.Skin.Binds = Rig.Binds;
			O.Skin.InverseBinds = Rig.InverseBinds;
			return O;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKfBoxHalves, "Kerfline.Slicer.BoxHalves", KfTestFlags)
bool FKfBoxHalves::RunTest(const FString&)
{
	const FSlMesh M = KfTest::Box(50);
	TestTrue(TEXT("input box is watertight by weld (24 verts, seams)"), WatertightReport(M).IsWatertight());
	FSliceResult R;
	TestTrue(TEXT("plane hits"), Slice(M, FVector3d(0.3, 0.2, 1).GetSafeNormal(), 10.0, KfTest::Opts(), R));
	TestEqual(TEXT("two pieces"), R.Fragments.Num(), 2);
	TestEqual(TEXT("one cap loop"), R.Stats.Loops, 1);
	KfTest::AllWatertight(*this, R, TEXT("box"));
	double V = 0;
	for (const FFragment& F : R.Fragments) V += KfTest::FragmentVolume(F);
	TestTrue(FString::Printf(TEXT("volume conserved (%.1f vs 1e6)"), V), FMath::Abs(V - 1e6) < 1.0);
	bool bCapMat = false;
	for (const FFragment& F : R.Fragments) for (uint16 Mt : F.Mesh.TriMaterial) bCapMat |= Mt == KfMat::CrateIn;
	TestTrue(TEXT("caps use the interior material"), bCapMat);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKfThroughVertices, "Kerfline.Slicer.ThroughVerticesAndMisses", KfTestFlags)
bool FKfThroughVertices::RunTest(const FString&)
{
	const FSlMesh M = KfTest::Box(50, 2); // vertices and edges lie on x = 0
	FSliceResult R;
	TestTrue(TEXT("plane through vertices hits"), Slice(M, FVector3d(1, 0, 0), 0.0, KfTest::Opts(), R));
	TestEqual(TEXT("two pieces"), R.Fragments.Num(), 2);
	KfTest::AllWatertight(*this, R, TEXT("through vertices"));
	FSliceResult Miss, Touch;
	TestFalse(TEXT("plane missing the mesh is a no-op"), Slice(M, FVector3d(0, 0, 1), 200.0, KfTest::Opts(), Miss));
	TestFalse(TEXT("plane touching a face is a no-op"), Slice(M, FVector3d(0, 0, 1), 50.0, KfTest::Opts(), Touch) && Touch.Fragments.Num() > 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKfTorus, "Kerfline.Slicer.TorusCaps", KfTestFlags)
bool FKfTorus::RunTest(const FString&)
{
	const FSlMesh M = KfTest::Torus();
	TestTrue(FString::Printf(TEXT("torus watertight (%s)"), *WatertightReport(M).ToString()), WatertightReport(M).IsWatertight());
	FSliceResult H;
	TestTrue(TEXT("horizontal cut hits"), Slice(M, FVector3d(0, 0, 1), 1.3, KfTest::Opts(), H));
	TestEqual(TEXT("horizontal: 2 pieces"), H.Fragments.Num(), 2);
	TestEqual(TEXT("horizontal: annulus cap has one hole"), H.Stats.Holes, 1);
	KfTest::AllWatertight(*this, H, TEXT("torus horizontal"));
	FSliceResult V;
	TestTrue(TEXT("vertical cut hits"), Slice(M, FVector3d(1, 0, 0), 0.7, KfTest::Opts(), V));
	TestEqual(TEXT("vertical: 2 pieces"), V.Fragments.Num(), 2);
	TestEqual(TEXT("vertical: 2 separate disc loops"), V.Stats.Loops, 2);
	TestEqual(TEXT("vertical: no holes"), V.Stats.Holes, 0);
	KfTest::AllWatertight(*this, V, TEXT("torus vertical"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKfHollowOrb, "Kerfline.Slicer.HollowOrbCavity", KfTestFlags)
bool FKfHollowOrb::RunTest(const FString&)
{
	const FSlMesh M = KfTest::Orb();
	FSliceResult R;
	TestTrue(TEXT("cut hits"), Slice(M, FVector3d(0, 0, 1), 3.1, KfTest::Opts(), R));
	TestEqual(TEXT("the cavity stays with its shell (2 pieces, not 3+)"), R.Fragments.Num(), 2);
	TestEqual(TEXT("ring caps: 1 hole"), R.Stats.Holes, 1);
	KfTest::AllWatertight(*this, R, TEXT("orb"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKfTriangulate, "Kerfline.Slicer.Triangulate2D", KfTestFlags)
bool FKfTriangulate::RunTest(const FString&)
{
	// 10x10 square with a 4x4 hole: 8 triangles, area 84
	const TArray<double> D = { 0, 0, 10, 0, 10, 10, 0, 10, 3, 3, 3, 7, 7, 7, 7, 3 };
	const TArray<int32> T = Triangulate2D(D, { 4 });
	TestEqual(TEXT("triangle count"), T.Num() / 3, 8);
	double Area = 0;
	for (int32 i = 0; i + 2 < T.Num(); i += 3)
	{
		const FVector2d A(D[2 * T[i]], D[2 * T[i] + 1]), B(D[2 * T[i + 1]], D[2 * T[i + 1] + 1]), C(D[2 * T[i + 2]], D[2 * T[i + 2] + 1]);
		Area += FVector2d::CrossProduct(B - A, C - A) * 0.5;
	}
	TestTrue(FString::Printf(TEXT("area 84 (got %.3f)"), Area), FMath::Abs(FMath::Abs(Area) - 84.0) < 1e-6);
	// comb with collinear points
	const TArray<double> Comb = { 0, 0, 2, 0, 4, 0, 6, 0, 6, 4, 5, 4, 5, 1, 4, 1, 4, 4, 3, 4, 3, 1, 2, 1, 2, 4, 1, 4, 1, 1, 0, 1 };
	const TArray<int32> Tc = Triangulate2D(Comb, {});
	TestEqual(TEXT("comb triangle count (n - 2)"), Tc.Num() / 3, Comb.Num() / 2 - 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKfRepeated, "Kerfline.Slicer.RepeatedSlicing", KfTestFlags)
bool FKfRepeated::RunTest(const FString&)
{
	FRandomStream Rng(1234);
	for (int32 Shape = 0; Shape < 2; ++Shape)
	{
		TArray<FSlMesh> Pool = { Shape == 0 ? KfTest::Box(40) : KfTest::Torus() };
		const double V0 = KfTest::Volume(Pool[0]);
		int32 Cuts = 0;
		for (int32 c = 0; c < 25; ++c)
		{
			int32 Pick = 0;
			for (int32 i = 1; i < Pool.Num(); ++i) if (KfTest::Volume(Pool[i]) > KfTest::Volume(Pool[Pick])) Pick = i;
			const FSlMesh M = Pool[Pick];
			const FBounds Bb = ComputeBounds(M.A[A_Pos]);
			const FVector3d N = FVector3d(Rng.FRandRange(-1, 1), Rng.FRandRange(-1, 1), Rng.FRandRange(-1, 1)).GetSafeNormal();
			const FVector3d P = FMath::Lerp(Bb.Min, Bb.Max, FVector3d(Rng.FRandRange(0.3, 0.7), Rng.FRandRange(0.3, 0.7), Rng.FRandRange(0.3, 0.7)));
			FSliceResult R;
			if (!Slice(M, N, FVector3d::DotProduct(N, P), KfTest::Opts(), R) || R.Fragments.Num() < 2) continue;
			++Cuts;
			if (!KfTest::AllWatertight(*this, R, Shape == 0 ? TEXT("box sequence") : TEXT("torus sequence"))) return false;
			Pool.RemoveAt(Pick);
			for (FFragment& F : R.Fragments) Pool.Add(MoveTemp(F.Mesh));
		}
		double V = 0;
		for (const FSlMesh& M : Pool) V += KfTest::Volume(M);
		TestTrue(FString::Printf(TEXT("shape %d: %d cuts, volume conserved (%.2f vs %.2f)"), Shape, Cuts, V, V0), Cuts >= 15 && FMath::Abs(V - V0) < V0 * 1e-4);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKfHullMass, "Kerfline.Slicer.HullAndMass", KfTestFlags)
bool FKfHullMass::RunTest(const FString&)
{
	const FSlMesh M = KfTest::Box(50);
	const FHull H = ConvexHull(M.A[A_Pos]);
	double V; FVector3d C;
	MassProperties(H, V, C);
	TestTrue(FString::Printf(TEXT("hull volume 1e6 (got %.1f)"), V), FMath::Abs(V - 1e6) < 10.0);
	TestTrue(TEXT("centre of mass at origin"), C.Length() < 1e-3);
	FSliceResult R;
	Slice(M, FVector3d(0, 0, 1), 30.0, KfTest::Opts(), R);
	for (const FFragment& F : R.Fragments)
	{
		const FBounds B = ComputeBounds(F.Mesh.A[A_Pos]);
		FVector3f HMin(1e9f), HMax(-1e9f);
		for (const FVector3f& P : F.Hull.Verts) { HMin = FVector3f::Min(HMin, P); HMax = FVector3f::Max(HMax, P); }
		TestTrue(TEXT("hull is shortened with the piece"), FMath::Abs(double(HMax.Z - HMin.Z) - (B.Max.Z - B.Min.Z)) < 0.5);
		TestTrue(TEXT("piece mesh is centred on its centre of mass"), FMath::Abs(F.Mesh.Pos(0).Z) < 100.0 && FMath::Abs((B.Max.Z + B.Min.Z) * 0.5) < 0.5);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKfHumanoidWatertight, "Kerfline.Skinned.HumanoidWatertight", KfTestFlags)
bool FKfHumanoidWatertight::RunTest(const FString&)
{
	for (int32 Kind = 0; Kind < 2; ++Kind)
	{
		const KfMesh::FHumanoid H = KfMesh::MakeHumanoid(Kind == 0 ? KfMesh::EHumanoid::Hollow : KfMesh::EHumanoid::Engineer);
		const FWatertight W = WatertightReport(H.Mesh);
		TestTrue(FString::Printf(TEXT("%s body watertight (%s)"), Kind == 0 ? TEXT("Hollow") : TEXT("Engineer"), *W.ToString()), W.IsWatertight());
		bool bWeights = true;
		const TArray<float>& Wt = H.Mesh.A[A_Wgt];
		for (int32 v = 0; v < H.Mesh.VertexCount; ++v)
		{
			const double S = Wt[4 * v] + Wt[4 * v + 1] + Wt[4 * v + 2] + Wt[4 * v + 3];
			if (FMath::Abs(S - 1.0) > 1e-4) { bWeights = false; break; }
		}
		TestTrue(TEXT("weights sum to one"), bWeights);
		TestEqual(TEXT("18 bones"), H.Skeleton.Num(), 18);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKfRestCut, "Kerfline.Skinned.ChestCutFourPieces", KfTestFlags)
bool FKfRestCut::RunTest(const FString&)
{
	KfTest::FHumanoidFixture F;
	FSliceResult R;
	// pitfall: cutting through the shoulder blend would fuse arm and torso loops; z 125 is clear of it
	TestTrue(TEXT("cut hits"), Slice(*F.Mesh, FVector3d(0, 0, 1), 125.0, F.SkinOpts(true), R));
	TestEqual(TEXT("4 pieces: two arms, upper body, lower body"), R.Fragments.Num(), 4);
	TestTrue(TEXT("an anchor (the hips) keeps animating"), R.AnchorIndex >= 0);
	KfTest::AllWatertight(*this, R, TEXT("chest cut"));
	if (R.AnchorIndex >= 0)
	{
		const FFragment& A = R.Fragments[R.AnchorIndex];
		TestTrue(TEXT("anchor is skinned"), A.bSkinned && A.Mesh.IsSkinned());
		TestTrue(FString::Printf(TEXT("anchor skeleton trimmed (%d bones)"), A.Skeleton.Num()), A.Skeleton.Num() < 18 && A.Skeleton.Find(FName(TEXT("hips"))) >= 0);
		TestTrue(TEXT("anchor lost the head"), A.Skeleton.Find(FName(TEXT("head"))) < 0);
		// inverse skinning: re-skinning the anchor at the cut pose puts its cap on the plane
		FKfSkinnedBody B;
		B.Set(MakeShared<FSlMesh, ESPMode::ThreadSafe>(A.Mesh), A.Skeleton, A.Binds, A.InverseBinds);
		TArray<float> P;
		SkinPositions(A.Mesh, B.Pal, P);
		double MaxZ = -1e9;
		for (int32 v = 0; v < A.Mesh.VertexCount; ++v) MaxZ = FMath::Max(MaxZ, (double)P[3 * v + 2]);
		TestTrue(FString::Printf(TEXT("anchor ends at the plane (max z %.4f)"), MaxZ), FMath::Abs(MaxZ - 125.0) < 1e-2);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKfTopple, "Kerfline.Skinned.ToppleRule", KfTestFlags)
bool FKfTopple::RunTest(const FString&)
{
	KfTest::FHumanoidFixture F;
	FSliceResult R;
	TestTrue(TEXT("shin cut hits"), Slice(*F.Mesh, FVector3d(0, 0, 1), 30.0, F.SkinOpts(true), R));
	TestEqual(TEXT("3 pieces: two feet and the body"), R.Fragments.Num(), 3);
	TestEqual(TEXT("no anchor: the body loses its feet and topples"), R.AnchorIndex, -1);
	KfTest::AllWatertight(*this, R, TEXT("shin cut"));
	FSliceResult R2;
	Slice(*F.Mesh, FVector3d(0, 0, 1), 30.0, F.SkinOpts(false), R2);
	TestTrue(TEXT("without the foot rule the hips piece stays the anchor"), R2.AnchorIndex >= 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKfSecondGeneration, "Kerfline.Skinned.SecondGeneration", KfTestFlags)
bool FKfSecondGeneration::RunTest(const FString&)
{
	KfTest::FHumanoidFixture F;
	// pose: right arm raised, then cut it off at the shoulder
	KfRig::PointBone(F.Rig.Skel, F.Rig.Local, F.Rig.Bone(TEXT("upperarm_R")), F.Rig.Bone(TEXT("forearm_R")), FVector3d(0.3, 0.6, 0.5).GetSafeNormal());
	F.Rig.Evaluate();
	FSliceResult R;
	TestTrue(TEXT("arm cut hits"), Slice(*F.Mesh, FVector3d(0, 1, 0), 26.0, F.SkinOpts(true), R));
	TestTrue(TEXT("anchor survives"), R.AnchorIndex >= 0);
	KfTest::AllWatertight(*this, R, TEXT("arm cut"));
	if (R.AnchorIndex < 0) return false;
	FFragment& A = R.Fragments[R.AnchorIndex];
	KfTest::FHumanoidFixture G; // reuse the option builder with the trimmed rig
	G.Mesh = MakeShared<FSlMesh, ESPMode::ThreadSafe>(MoveTemp(A.Mesh));
	G.Rig.Set(G.Mesh, A.Skeleton, A.Binds, A.InverseBinds);
	TestFalse(TEXT("the right hand is gone"), G.Rig.OwnsBone(TEXT("hand_R")));
	TestTrue(TEXT("the left hand remains"), G.Rig.OwnsBone(TEXT("hand_L")));
	// a different pose: head turned and bent, then decapitate
	const int32 Head = G.Rig.Bone(TEXT("head")), Neck = G.Rig.Bone(TEXT("neck"));
	TestTrue(TEXT("trimmed skeleton keeps head and neck"), Head >= 0 && Neck >= 0);
	if (Neck >= 0) G.Rig.Local[Neck] = FQuat4d(FVector3d(0, 0, 1), 0.6) * FQuat4d(FVector3d(0, 1, 0), 0.3);
	G.Rig.Evaluate();
	FSliceResult R2;
	TestTrue(TEXT("neck cut hits"), Slice(*G.Mesh, FVector3d(0, 0, 1), 152.0, G.SkinOpts(true), R2));
	TestTrue(TEXT("second generation: anchor survives"), R2.AnchorIndex >= 0);
	KfTest::AllWatertight(*this, R2, TEXT("neck cut"));
	if (R2.AnchorIndex >= 0)
	{
		FKfSkinnedBody B;
		B.Set(MakeShared<FSlMesh, ESPMode::ThreadSafe>(R2.Fragments[R2.AnchorIndex].Mesh), R2.Fragments[R2.AnchorIndex].Skeleton, R2.Fragments[R2.AnchorIndex].Binds, R2.Fragments[R2.AnchorIndex].InverseBinds);
		TestFalse(TEXT("head removed in generation two"), B.OwnsBone(TEXT("head")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKfMergeWeights, "Kerfline.Skinned.MergeWeights", KfTestFlags)
bool FKfMergeWeights::RunTest(const FString&)
{
	const float Ja[4] = { 2, 0, 0, 0 }, Wa[4] = { 1, 0, 0, 0 };
	const float Jb[4] = { 5, 2, 0, 0 }, Wb[4] = { 0.75f, 0.25f, 0, 0 };
	float J[8], W[8];
	for (int32 i = 0; i < 4; ++i) { J[i] = Ja[i]; W[i] = Wa[i]; J[4 + i] = Jb[i]; W[4 + i] = Wb[i]; }
	TArray<float> OJ, OW;
	MergeWeights(J, W, 0, 1, 0.5, OJ, OW);
	double Sum = 0, W2 = 0, W5 = 0;
	for (int32 i = 0; i < 4; ++i)
	{
		Sum += OW[i];
		if (FMath::RoundToInt(OJ[i]) == 2) W2 += OW[i];
		if (FMath::RoundToInt(OJ[i]) == 5) W5 += OW[i];
	}
	TestTrue(TEXT("normalized"), FMath::Abs(Sum - 1.0) < 1e-5);
	TestTrue(FString::Printf(TEXT("bone 2 blended to 0.625 (got %.4f)"), W2), FMath::Abs(W2 - 0.625) < 1e-4);
	TestTrue(FString::Printf(TEXT("bone 5 blended to 0.375 (got %.4f)"), W5), FMath::Abs(W5 - 0.375) < 1e-4);
	return true;
}

#endif
