// Kerf Slicer - static meshes to sliceable pieces.
#include "KfSliceLibrary.h"
#include "KfDebris.h"
#include "KfSliceSubsystem.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Rendering/PositionVertexBuffer.h"
#include "Rendering/StaticMeshVertexBuffer.h"
#include "StaticMeshResources.h"

DEFINE_LOG_CATEGORY_STATIC(LogKerfSlicer, Log, All);

using namespace Kf;

bool UKfSliceLibrary::ReadStaticMesh(const UStaticMesh* Mesh, const FVector& Scale, TFunctionRef<int32(int32)> MaterialOfSlot, FSlMesh& Out, FString& OutError, int32 LOD)
{
	Out = FSlMesh();
	if (!Mesh) { OutError = TEXT("no mesh"); return false; }
	const FStaticMeshRenderData* RD = Mesh->GetRenderData();
	if (!RD || !RD->LODResources.IsValidIndex(LOD)) { OutError = TEXT("no render data"); return false; }
	const FStaticMeshLODResources& L = RD->LODResources[LOD];
	const FPositionVertexBuffer& PB = L.VertexBuffers.PositionVertexBuffer;
	const FStaticMeshVertexBuffer& VB = L.VertexBuffers.StaticMeshVertexBuffer;
	TArray<uint32> Idx;
	if (PB.GetNumVertices() > 0 && PB.GetVertexData() && VB.GetTangentData() && VB.GetTexCoordData()) L.IndexBuffer.GetCopy(Idx);
	if (Idx.Num() == 0)
	{
		OutError = FString::Printf(TEXT("%s has no CPU-readable triangles: turn on Allow CPU Access in its Static Mesh editor (needed in packaged games)"), *Mesh->GetName());
		return false;
	}
	const int32 Nv = PB.GetNumVertices();
	const bool bUV = VB.GetNumTexCoords() > 0;
	Out.VertexCount = Nv;
	Out.A[A_Pos].SetNumUninitialized(Nv * 3);
	Out.A[A_Nrm].SetNumUninitialized(Nv * 3);
	Out.A[A_UV].SetNumZeroed(Nv * 2);
	// a mirrored scale turns the mesh inside out: flip the winding back
	const bool bMirror = Scale.X * Scale.Y * Scale.Z < 0;
	const FVector NScale(Scale.Y * Scale.Z, Scale.X * Scale.Z, Scale.X * Scale.Y); // normals transform by the cofactor
	for (int32 V = 0; V < Nv; ++V)
	{
		const FVector3f P = PB.VertexPosition(V);
		const FVector3f N = (FVector3f(VB.VertexTangentZ(V)) * FVector3f(NScale)).GetSafeNormal();
		Out.A[A_Pos][3 * V] = P.X * Scale.X; Out.A[A_Pos][3 * V + 1] = P.Y * Scale.Y; Out.A[A_Pos][3 * V + 2] = P.Z * Scale.Z;
		Out.A[A_Nrm][3 * V] = N.X; Out.A[A_Nrm][3 * V + 1] = N.Y; Out.A[A_Nrm][3 * V + 2] = N.Z;
		if (bUV) { const FVector2f T = VB.GetVertexUV(V, 0); Out.A[A_UV][2 * V] = T.X; Out.A[A_UV][2 * V + 1] = T.Y; }
	}
	// engine triangles wind (A, C, B) relative to the slicer's front side
	for (const FStaticMeshSection& S : L.Sections)
	{
		const uint16 Mat = (uint16)FMath::Max(0, MaterialOfSlot(S.MaterialIndex));
		for (uint32 T = 0; T < S.NumTriangles; ++T)
		{
			const uint32 B = S.FirstIndex + 3 * T;
			if (B + 2 >= (uint32)Idx.Num()) break;
			const uint32 I0 = Idx[B], I1 = Idx[B + 1], I2 = Idx[B + 2];
			if (I0 == I1 || I1 == I2 || I0 == I2) continue;
			Out.Indices.Add(I0);
			Out.Indices.Add(bMirror ? I1 : I2);
			Out.Indices.Add(bMirror ? I2 : I1);
			Out.TriMaterial.Add(Mat);
		}
	}
	if (Out.Indices.Num() == 0) { OutError = TEXT("no triangles"); return false; }
	PrepareMesh(Out); // tangents, colours, weld, clusters, topology
	return true;
}

static AKfDebris* KfSpawnStatic(UKfSliceSubsystem* Sub, const UStaticMesh* Mesh, const FTransform& Xf, TFunctionRef<UMaterialInterface*(int32)> MaterialOfSlot, UMaterialInterface* Interior, bool bSimulate)
{
	FSlMesh M;
	FString Err;
	const bool bOk = UKfSliceLibrary::ReadStaticMesh(Mesh, Xf.GetScale3D(), [&](int32 Slot) { return Sub->RegisterMaterial(MaterialOfSlot(Slot), Interior); }, M, Err);
	if (!bOk)
	{
		UE_LOG(LogKerfSlicer, Warning, TEXT("Kerf Slicer: cannot make %s sliceable: %s"), Mesh ? *Mesh->GetName() : TEXT("(null)"), *Err);
		return nullptr;
	}
	return Sub->SpawnMesh(MoveTemp(M), FTransform(Xf.GetRotation(), Xf.GetLocation()), bSimulate);
}

AKfDebris* UKfSliceLibrary::MakeSliceable(UStaticMeshComponent* C, UMaterialInterface* Interior, bool bSimulate, bool bKeepOnLimit)
{
	UKfSliceSubsystem* Sub = UKfSliceSubsystem::Get(C);
	if (!C || !Sub || !C->GetStaticMesh()) return nullptr;
	AKfDebris* D = KfSpawnStatic(Sub, C->GetStaticMesh(), C->GetComponentTransform(), [C](int32 Slot) { return C->GetMaterial(Slot); }, Interior, bSimulate);
	if (!D) return nullptr;
	D->bKeepAlive = bKeepOnLimit;
	// the original goes away: a static mesh actor entirely, otherwise just this component
	AActor* Owner = C->GetOwner();
	if (AStaticMeshActor* SMA = Cast<AStaticMeshActor>(Owner); SMA && SMA->GetStaticMeshComponent() == C) SMA->Destroy();
	else
	{
		C->SetVisibility(false);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetSimulatePhysics(false);
	}
	return D;
}

AKfDebris* UKfSliceLibrary::SpawnSliceableMesh(const UObject* Ctx, UStaticMesh* Mesh, FTransform Xf, UMaterialInterface* Interior, bool bSimulate, UMaterialInterface* Override)
{
	UKfSliceSubsystem* Sub = UKfSliceSubsystem::Get(Ctx);
	if (!Sub || !Mesh) return nullptr;
	return KfSpawnStatic(Sub, Mesh, Xf, [Mesh, Override](int32 Slot) { return Override ? Override : Mesh->GetMaterial(Slot); }, Interior, bSimulate);
}

bool UKfSliceLibrary::SliceActor(const UObject* Ctx, AActor* Target, FVector Point, FVector Normal)
{
	UKfSliceSubsystem* Sub = UKfSliceSubsystem::Get(Ctx ? Ctx : Target);
	return Sub && Sub->SliceActor(Target, Point, Normal);
}

int32 UKfSliceLibrary::SliceAllInRadius(const UObject* Ctx, FVector Point, FVector Normal, float Radius)
{
	UKfSliceSubsystem* Sub = UKfSliceSubsystem::Get(Ctx);
	if (!Sub) return 0;
	const FVector N = Normal.GetSafeNormal();
	if (N.IsNearlyZero()) return 0;
	const double D = FVector::DotProduct(N, Point);
	TArray<AActor*> Hit;
	for (const TWeakObjectPtr<AActor>& W : Sub->GetSliceables())
	{
		AActor* A = W.Get();
		IKfSliceable* S = Sub->AsSliceable(A);
		if (!S) continue;
		const FBox B = S->KfBounds();
		if (!B.IsValid || B.ComputeSquaredDistanceToPoint(Point) > FMath::Square(Radius)) continue;
		const FVector E = B.GetExtent();
		const double R = FMath::Abs(N.X) * E.X + FMath::Abs(N.Y) * E.Y + FMath::Abs(N.Z) * E.Z;
		if (FMath::Abs(FVector::DotProduct(N, B.GetCenter()) - D) <= R) Hit.Add(A);
	}
	int32 Count = 0;
	for (AActor* A : Hit) if (Sub->RequestSlice(A, N, D)) ++Count;
	return Count;
}

bool UKfSliceLibrary::IsSliceable(const UObject* Ctx, AActor* Actor)
{
	const UKfSliceSubsystem* Sub = UKfSliceSubsystem::Get(Ctx ? Ctx : Actor);
	return Sub && Sub->AsSliceable(Actor) != nullptr;
}
