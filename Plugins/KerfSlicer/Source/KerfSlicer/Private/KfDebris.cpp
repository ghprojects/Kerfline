// Kerf Slicer - rigid sliceable pieces.
#include "KfDebris.h"
#include "KfProfile.h"
#include "KfSliceSubsystem.h"
#include "KfSlicerSettings.h"
#include "ProceduralMeshComponent.h"

using namespace Kf;

AKfDebris::AKfDebris()
{
	PrimaryActorTick.bCanEverTick = true;
	Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Mesh"));
	Mesh->bUseComplexAsSimpleCollision = false;
	Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Mesh->SetCollisionObjectType(ECC_PhysicsBody);
	Mesh->SetCollisionResponseToAllChannels(ECR_Block);
	Mesh->SetCollisionResponseToChannel(ECC_Pawn, UKfSlicerSettings::Get().bPiecesBlockPawns ? ECR_Block : ECR_Ignore); // pieces never trap a character
	Mesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	RootComponent = Mesh;
}

void AKfDebris::InitPiece(TSharedPtr<FSlMesh, ESPMode::ThreadSafe> InGeo, const FHull& InHull, double InVolume, bool bFresh, bool bSimulate)
{
	const UKfSlicerSettings& Set = UKfSlicerSettings::Get();
	Geo = InGeo;
	Hull = InHull;
	Volume = InVolume;
	Sections.Build(*Geo);
	Sections.Upload(Mesh, *Geo, true);

	KF_PROF(Collision);
	TArray<FVector> Pts;
	for (const FVector3f& V : Hull.Verts) Pts.Add(FVector(V));
	Mesh->ClearCollisionConvexMeshes();
	Mesh->AddCollisionConvexMesh(Pts);

	// overlapping new pieces would push each other apart violently: cap the push-out speed and (with a
	// free object channel) give fresh siblings a short window in which they ignore each other
	Mesh->BodyInstance.SetMaxDepenetrationVelocity(Set.MaxDepenetrationVelocity);
	Mesh->SetCollisionResponseToChannel(ECC_Pawn, Set.bPiecesBlockPawns ? ECR_Block : ECR_Ignore);
	if (bFresh && Set.bUseFreshPieceChannel)
	{
		FreshTimer = Set.FreshPieceGrace;
		Mesh->SetCollisionObjectType(Set.FreshPieceChannel);
		Mesh->SetCollisionResponseToChannel(Set.FreshPieceChannel, ECR_Ignore);
	}
	Mesh->SetSimulatePhysics(bSimulate);
	const double Cm3 = FMath::Max(Volume, 1.0);
	Mesh->SetMassOverrideInKg(NAME_None, (float)FMath::Clamp(Cm3 * Set.Density, (double)Set.MinMass, (double)Set.MaxMass), true);
	Mesh->SetLinearDamping(Set.LinearDamping);
	Mesh->SetAngularDamping(Set.AngularDamping);
}

void AKfDebris::BeginPlay()
{
	Super::BeginPlay();
	if (UKfSliceSubsystem* S = UKfSliceSubsystem::Get(this)) { S->RegisterSliceable(this, this); S->NotePiece(this); }
}

void AKfDebris::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UKfSliceSubsystem* S = UKfSliceSubsystem::Get(this)) S->UnregisterSliceable(this);
	Super::EndPlay(Reason);
}

void AKfDebris::Tick(float Dt)
{
	KF_PROF(DebrisTick);
	Super::Tick(Dt);
	Age += Dt;
	if (FreshTimer > 0)
	{
		FreshTimer -= Dt;
		if (FreshTimer <= 0)
		{
			const ECollisionChannel Fresh = UKfSlicerSettings::Get().FreshPieceChannel;
			Mesh->SetCollisionObjectType(ECC_PhysicsBody);
			Mesh->SetCollisionResponseToChannel(Fresh, ECR_Block);
		}
	}
	const UKfSlicerSettings& Set = UKfSlicerSettings::Get();
	if (GetActorLocation().Z < Set.KillZ) Destroy();
	else if (!bKeepAlive && Volume < Set.CrumbVolume && Set.CrumbLifetime > 0 && Age > Set.CrumbLifetime) Destroy(); // crumbs
}

void AKfDebris::SetOverrideMaterial(UMaterialInterface* Material)
{
	if (!Mesh) return;
	for (int32 i = 0; i < Sections.Secs.Num(); ++i)
		Mesh->SetMaterial(i, Material ? Material : UKfSliceSubsystem::MaterialFor(this, Sections.Secs[i].Mat));
}

bool AKfDebris::KfRayHit(const FVector& O, const FVector& D, double MaxDist, double& OutDist)
{
	if (!Geo.IsValid() || bRewinding) return false;
	// whole piece first: most rays miss most of the (up to 160) pieces
	const FBox B = Mesh->Bounds.GetBox();
	if (B.IsValid && !FMath::LineBoxIntersection(B.ExpandBy(1.0), O, O + D * MaxDist, D * MaxDist)) return false;
	const FTransform& Xf = Mesh->GetComponentTransform();
	const FVector3d Lo(Xf.InverseTransformPosition(O)), Ld(Xf.InverseTransformVectorNoScale(D));
	double T;
	if (!KfUtil::RayMesh(*Geo, Geo->A[A_Pos], Geo->Cache->ClusterBounds, Lo, Ld, MaxDist, T)) return false;
	OutDist = T;
	return true;
}

FBox AKfDebris::KfBounds() const
{
	return Mesh ? Mesh->Bounds.GetBox() : FBox(ForceInit);
}

bool AKfDebris::KfPrepareSlice(const FVector& WorldN, double WorldD, FKfSliceJob& Job)
{
	if (bBusy || bRewinding || !Geo.IsValid()) return false;
	const FTransform Xf = Mesh->GetComponentTransform();
	KfUtil::PlaneToLocal(Xf, WorldN, WorldD, Job.N, Job.D);
	Job.Mesh = Geo;
	Job.CutToWorld = FTransform(Xf.GetRotation(), Xf.GetLocation());
	Job.LinearVelocity = Mesh->GetPhysicsLinearVelocity();
	Job.AngularVelocity = Mesh->GetPhysicsAngularVelocityInRadians();
	Job.CenterOfMass = Xf.GetLocation(); // meshes are centred on their centre of mass
	bBusy = true;
	return true;
}

void AKfDebris::KfApplySlice(FKfSliceJob& Job)
{
	bBusy = false;
	if (!Job.bOk) return;
	UKfSliceSubsystem* Sub = UKfSliceSubsystem::Get(this);
	if (!Sub) return;
	const double Sep = UKfSlicerSettings::Get().SeparationSpeed;
	// velocity transfer: each piece inherits the parent's velocity at its own centre of mass, plus a
	// small push away from the cut so the halves visibly separate
	const FVector V = Mesh->GetPhysicsLinearVelocity(), W = Mesh->GetPhysicsAngularVelocityInRadians();
	for (const FFragment& Fr : Job.Result.Fragments)
	{
		const FVector ComW = Job.CutToWorld.TransformPosition(FVector(Fr.Com));
		const FVector Push = bPiecesSimulate ? Job.WorldN * (Fr.Side == POS ? Sep : -Sep) : FVector::ZeroVector;
		Sub->SpawnPiece(Fr, Job.CutToWorld, V + FVector::CrossProduct(W, ComW - Job.CenterOfMass) + Push, W, true, bPiecesSimulate);
	}
	Destroy();
}
