// Kerfline - automation tests for Manny as a sliceable character (needs /Game/Characters/Mannequins).
// Run: UnrealEditor-Cmd Kerfline.uproject -ExecCmds="Automation RunTests Kerfline; Quit" -unattended -NullRHI
#include "Misc/AutomationTest.h"
#include "SlicerCore.h"
#include "KfMeshes.h"
#include "KfBody.h"
#include "KfManny.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace Kf;

static constexpr EAutomationTestFlags KfMannyTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

namespace KfMannyTest
{
	struct FFixture
	{
		const KfManny::FData& D = KfManny::Get();
		TSharedPtr<FSlMesh, ESPMode::ThreadSafe> Mesh;
		FKfSkinnedBody Rig;
		bool bOk = false;
		FFixture()
		{
			if (!D.bValid) return;
			Mesh = KfManny::BuildSliceable({ (uint16)KfMat::HollowA, (uint16)KfMat::HollowB });
			Rig.Set(Mesh, D.Skel, D.Binds, D.InverseBinds);
			Rig.MapSource(D.Skel);
			bOk = true;
		}
		FSliceOptions Opts() const
		{
			FSliceOptions O;
			O.InteriorOf = KfMat::InteriorTable();
			O.AccessoryMaterials = KfMat::AccessoryList();
			O.bHasSkin = true;
			O.Skin.Palette = Rig.Pal;
			O.Skin.PrevPalette = Rig.Pal;
			O.Skin.Dt = 1.0 / 60.0;
			O.Skin.AnchorBone = Rig.Bone(TEXT("pelvis"));
			O.Skin.RequireBones = { Rig.Bone(TEXT("foot_l")), Rig.Bone(TEXT("foot_r")) };
			O.Skin.Skeleton = Rig.Skel;
			O.Skin.Binds = Rig.Binds;
			O.Skin.InverseBinds = Rig.InverseBinds;
			return O;
		}
	};

	// Cut with every plane; each fragment must be closed (no open or doubled edges) with positive volume.
	int32 CutAll(FAutomationTestBase& T, const FFixture& F, const TArray<TPair<FVector3d, double>>& Planes, const TCHAR* What)
	{
		const FSliceOptions O = F.Opts();
		int32 Bad = 0, Hits = 0;
		for (const TPair<FVector3d, double>& P : Planes)
		{
			FSliceResult R;
			if (!Slice(*F.Mesh, P.Key, P.Value, O, R)) continue;
			++Hits;
			for (int32 i = 0; i < R.Fragments.Num(); ++i)
			{
				const FWatertight W = WatertightReport(R.Fragments[i].Mesh);
				const double V = SignedVolume(R.Fragments[i].Mesh.A[A_Pos], R.Fragments[i].Mesh.Indices);
				if (W.Boundary || W.NonManifold || W.Flipped || V <= 0)
				{
					++Bad;
					T.AddError(FString::Printf(TEXT("%s: plane n(%.2f %.2f %.2f) d %.1f, fragment %d/%d: %s, volume %.0f (loops %d holes %d open chains %d repaired %d)"),
						What, P.Key.X, P.Key.Y, P.Key.Z, P.Value, i, R.Fragments.Num(), *W.ToString(), V, R.Stats.Loops, R.Stats.Holes, R.Stats.OpenChains, R.Stats.Repaired));
					break;
				}
			}
		}
		T.AddInfo(FString::Printf(TEXT("%s: %d planes hit, %d with a bad fragment"), What, Hits, Bad));
		return Bad;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKfMannyLoad, "Kerfline.Manny.Load", KfMannyTestFlags)
bool FKfMannyLoad::RunTest(const FString&)
{
	KfMannyTest::FFixture F;
	if (!TestTrue(FString::Printf(TEXT("Manny loads (%s)"), *F.D.Error), F.bOk)) return false;
	TestEqual(TEXT("reference skeleton"), F.D.Skel.Num(), 89);
	TestTrue(FString::Printf(TEXT("LOD1 body (%d vertices, %d triangles)"), F.Mesh->VertexCount, F.Mesh->TriCount()), F.Mesh->VertexCount > 5000 && F.Mesh->TriCount() > 10000);
	const FWatertight W = WatertightReport(*F.Mesh);
	TestTrue(FString::Printf(TEXT("welded body is closed (%s)"), *W.ToString()), W.IsWatertight());
	TestTrue(TEXT("outward winding (positive volume)"), SignedVolume(F.Mesh->A[A_Pos], F.Mesh->Indices) > 0);
	bool bWeights = true;
	for (int32 v = 0; v < F.Mesh->VertexCount && bWeights; ++v)
	{
		const float* Wt = &F.Mesh->A[A_Wgt][4 * v];
		bWeights = FMath::Abs(Wt[0] + Wt[1] + Wt[2] + Wt[3] - 1.f) < 1e-4f;
	}
	TestTrue(TEXT("skin weights sum to one"), bWeights);
	for (int32 c = 0; c < KfManny::ClipCount; ++c) TestTrue(FString::Printf(TEXT("clip %d loaded"), c), F.D.Clips[c] != nullptr && F.D.Length[c] > 0);
	TestTrue(FString::Printf(TEXT("walk ground speed measured (%.0f cm/s)"), F.D.GroundSpeed[KfManny::Walk]), F.D.GroundSpeed[KfManny::Walk] > 50 && F.D.GroundSpeed[KfManny::Walk] < 600);
	// rest pose: the palette is the identity, so skinning reproduces the bind positions
	TArray<float> P;
	SkinPositions(*F.Mesh, F.Rig.Pal, P);
	double Err = 0;
	for (int32 i = 0; i < P.Num(); ++i) Err = FMath::Max(Err, (double)FMath::Abs(P[i] - F.Mesh->A[A_Pos][i]));
	TestTrue(FString::Printf(TEXT("rest pose skins to the bind pose (max error %.5f)"), Err), Err < 1e-3);
	// a sampled clip changes the pose
	TArray<FTransform> Pose;
	KfManny::Sample(KfManny::Walk, 0.3, Pose);
	TestEqual(TEXT("clip pose covers the skeleton"), Pose.Num(), F.D.Skel.Num());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKfMannyRestCuts, "Kerfline.Manny.RestPoseCuts", KfMannyTestFlags)
bool FKfMannyRestCuts::RunTest(const FString&)
{
	KfMannyTest::FFixture F;
	if (!TestTrue(TEXT("Manny loads"), F.bOk)) return false;
	TArray<TPair<FVector3d, double>> Planes;
	for (double Z = 5; Z <= 175; Z += 10) Planes.Add({ FVector3d(0, 0, 1), Z });
	for (double X = -80; X <= 80; X += 8) Planes.Add({ FVector3d(1, 0, 0), X });   // Manny's sides lie along X
	for (double Y = -20; Y <= 20; Y += 5) Planes.Add({ FVector3d(0, 1, 0), Y });
	for (double Z = 20; Z <= 160; Z += 20) Planes.Add({ FVector3d(0.5, 0.3, 1).GetSafeNormal(), Z });
	KfMannyTest::CutAll(*this, F, Planes, TEXT("rest pose"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKfMannyPosedCuts, "Kerfline.Manny.PosedCuts", KfMannyTestFlags)
bool FKfMannyPosedCuts::RunTest(const FString&)
{
	KfMannyTest::FFixture F;
	if (!TestTrue(TEXT("Manny loads"), F.bOk)) return false;
	TArray<FTransform> Pose;
	for (const int32 Clip : { (int32)KfManny::Walk, (int32)KfManny::Attack, (int32)KfManny::PistolIdle })
	{
		KfManny::Sample(Clip, F.D.Length[Clip] * 0.37, Pose);
		F.Rig.ResetPose();
		F.Rig.ApplyLocal(Pose);
		F.Rig.Evaluate();
		TArray<TPair<FVector3d, double>> Planes;
		for (double Z = 5; Z <= 175; Z += 10) Planes.Add({ FVector3d(0, 0, 1), Z });
		for (double X = -60; X <= 60; X += 10) Planes.Add({ FVector3d(1, 0, 0), X });
		KfMannyTest::CutAll(*this, F, Planes, *FString::Printf(TEXT("clip %d"), Clip));
	}
	// the smoke test's pose: right arm straight out, cut 14 cm outside the shoulder
	F.Rig.ResetPose();
	F.Rig.Evaluate();
	const FVector3d ShR = FVector3d(F.Rig.BonePos(F.Rig.Bone(TEXT("upperarm_r")))), ShL = FVector3d(F.Rig.BonePos(F.Rig.Bone(TEXT("upperarm_l"))));
	const FVector3d Out = FVector3d(ShR.X - ShL.X, ShR.Y - ShL.Y, 0).GetSafeNormal();
	KfRig::PointBone(F.Rig.Skel, F.Rig.Local, F.Rig.Bone(TEXT("upperarm_r")), F.Rig.Bone(TEXT("lowerarm_r")), Out);
	KfRig::PointBone(F.Rig.Skel, F.Rig.Local, F.Rig.Bone(TEXT("lowerarm_r")), F.Rig.Bone(TEXT("hand_r")), Out);
	F.Rig.Evaluate();
	const FVector3d Sh = FVector3d(F.Rig.BonePos(F.Rig.Bone(TEXT("upperarm_r"))));
	TArray<TPair<FVector3d, double>> Planes;
	for (double K = 4; K <= 30; K += 2) Planes.Add({ Out, FVector3d::DotProduct(Out, Sh) + K });
	KfMannyTest::CutAll(*this, F, Planes, TEXT("arm out"));
	return true;
}

#endif
