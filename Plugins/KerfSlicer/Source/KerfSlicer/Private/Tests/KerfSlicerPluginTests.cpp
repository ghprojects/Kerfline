// Kerf Slicer - plugin tests (Session Frontend > Automation, or -ExecCmds="Automation RunTests KerfSlicer").
#include "Misc/AutomationTest.h"
#include "KfMeshBuilder.h"
#include "KfSliceLibrary.h"
#include "SlicerCore.h"
#include "Engine/StaticMesh.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace Kf;

namespace
{
	// cut a closed mesh, check: two pieces, both watertight, volumes add up, the cut is one loop
	void CheckCut(FAutomationTestBase& T, const FString& What, const FSlMesh& M, const FVector3d& N, double D, double Expect)
	{
		const double V0 = SignedVolume(M.A[A_Pos], M.Indices);
		T.TestTrue(What + TEXT(": input volume"), FMath::IsNearlyEqual(V0, Expect, Expect * 0.001));
		FSliceOptions Opts;
		FSliceResult R;
		T.TestTrue(What + TEXT(": plane hits"), Slice(M, N.GetSafeNormal(), D, Opts, R));
		T.TestEqual(What + TEXT(": two pieces"), R.Fragments.Num(), 2);
		T.TestEqual(What + TEXT(": one cap loop"), R.Stats.Loops, 1);
		double Sum = 0;
		for (const FFragment& F : R.Fragments)
		{
			const FWatertight W = WatertightReport(F.Mesh);
			T.TestTrue(What + TEXT(": piece watertight (") + W.ToString() + TEXT(")"), W.IsWatertight());
			Sum += SignedVolume(F.Mesh.A[A_Pos], F.Mesh.Indices);
		}
		T.TestTrue(FString::Printf(TEXT("%s: volumes add up (%.1f of %.1f)"), *What, Sum, V0), FMath::IsNearlyEqual(Sum, V0, V0 * 0.001));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKerfSlicerBoxTest, "KerfSlicer.Core.BoxCut", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FKerfSlicerBoxTest::RunTest(const FString&)
{
	KfMesh::FBuilder B;
	KfMesh::AddBox(B, FVector3d::ZeroVector, FVector3d(50, 50, 50), 0, 2);
	const FSlMesh M = B.Build();
	CheckCut(*this, TEXT("box, slanted plane"), M, FVector3d(1, 0.3, 0.2), 10.0, 1e6);
	CheckCut(*this, TEXT("box, through a face plane"), M, FVector3d(0, 0, 1), 0.0, 1e6);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKerfSlicerCylinderTest, "KerfSlicer.Core.CylinderCut", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FKerfSlicerCylinderTest::RunTest(const FString&)
{
	KfMesh::FBuilder B;
	KfMesh::AddCylinder(B, FVector3d::ZeroVector, 40, 120, 32, 0, 1);
	const FSlMesh M = B.Build();
	const double V = SignedVolume(M.A[A_Pos], M.Indices);
	CheckCut(*this, TEXT("cylinder, diagonal"), M, FVector3d(0.4, 0, 1), 5.0, V);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKerfSlicerStaticMeshTest, "KerfSlicer.StaticMesh.EngineCube", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FKerfSlicerStaticMeshTest::RunTest(const FString&)
{
	const UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!TestNotNull(TEXT("engine cube"), Cube)) return false;
	for (const FVector& Scale : { FVector(1, 1, 1), FVector(2, 0.5, 1.5), FVector(-1, 1, 1) })
	{
		FSlMesh M;
		FString Err;
		const bool bOk = UKfSliceLibrary::ReadStaticMesh(Cube, Scale, [](int32 Slot) { return Slot; }, M, Err);
		const FString What = FString::Printf(TEXT("cube scaled %s"), *Scale.ToString());
		if (!TestTrue(What + TEXT(": readable (") + Err + TEXT(")"), bOk)) continue;
		const double Expect = 1e6 * FMath::Abs(Scale.X * Scale.Y * Scale.Z);
		TestTrue(What + TEXT(": welded watertight"), WatertightReport(M).IsWatertight());
		CheckCut(*this, What, M, FVector3d(1, 0.2, 0.1), 7.0, Expect);
	}
	return true;
}

#endif
