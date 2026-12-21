// Kerf Slicer - slice queue, pieces, materials.
#include "KfSliceSubsystem.h"
#include "KfDebris.h"
#include "KfProfile.h"
#include "KfSlicerSettings.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Materials/Material.h"
#include "MaterialDomain.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "UObject/UObjectIterator.h"

using namespace Kf;

static double KfNowMs() { return FPlatformTime::Seconds() * 1000.0; }

static FAutoConsoleCommandWithWorldAndArgs GKfShowCuts(TEXT("Kerf.ShowCuts"), TEXT("Kerf.ShowCuts 0/1: draw the outline of each cut for a moment."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (UKfSliceSubsystem* S = UKfSliceSubsystem::Get(World)) S->bShowCuts = Args.Num() > 0 ? FCString::Atoi(*Args[0]) != 0 : !S->bShowCuts;
	}));

UKfSliceSubsystem* UKfSliceSubsystem::Get(const UObject* Ctx)
{
	const UWorld* W = Ctx ? Ctx->GetWorld() : nullptr;
	return W ? W->GetSubsystem<UKfSliceSubsystem>() : nullptr;
}

bool UKfSliceSubsystem::DoesSupportWorldType(const EWorldType::Type T) const
{
	return T == EWorldType::Game || T == EWorldType::PIE;
}

TStatId UKfSliceSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UKfSliceSubsystem, STATGROUP_Tickables);
}

void UKfSliceSubsystem::Deinitialize()
{
	// worker tasks hold raw pointers into their jobs: let them finish before the jobs go away
	for (const FKfSliceJobPtr& J : Jobs) if (J.IsValid() && J->Task.IsValid()) J->Task.Wait();
	Jobs.Reset();
	Super::Deinitialize();
}

// ------------------------------------------------------------------- registry
void UKfSliceSubsystem::RegisterSliceable(AActor* A, IKfSliceable* S)
{
	if (!A || !S) return;
	Sliceables.AddUnique(A);
	SliceableOf.Add(A, S);
}

void UKfSliceSubsystem::UnregisterSliceable(AActor* A)
{
	Sliceables.Remove(A);
	SliceableOf.Remove(A);
}

IKfSliceable* UKfSliceSubsystem::AsSliceable(AActor* A) const
{
	if (!IsValid(A)) return nullptr;
	IKfSliceable* const* S = SliceableOf.Find(A);
	return S ? *S : nullptr;
}

AActor* UKfSliceSubsystem::RayFirst(const FVector& O, const FVector& D, double MaxDist, double& OutDist, const AActor* Ignore) const
{
	AActor* First = nullptr;
	double Best = MaxDist;
	for (const TWeakObjectPtr<AActor>& W : Sliceables)
	{
		AActor* A = W.Get();
		if (!A || A == Ignore) continue;
		IKfSliceable* S = AsSliceable(A);
		double T;
		if (S && S->KfRayHit(O, D, Best, T) && T < Best) { Best = T; First = A; }
	}
	OutDist = Best;
	return First;
}

// ------------------------------------------------------------------- cutting
bool UKfSliceSubsystem::RequestSlice(AActor* Target, const FVector& N, double D)
{
	IKfSliceable* S = AsSliceable(Target);
	const double Len = N.Size();
	if (!S || Len < 1e-9) return false;
	FKfSliceJobPtr Job = MakeShared<FKfSliceJob, ESPMode::ThreadSafe>();
	Job->Target = Target;
	Job->WorldN = N / Len;
	Job->RequestTime = KfNowMs();
	FillOptions(Job->Opts); // materials and cap UVs; the target may adjust them
	if (!S->KfPrepareSlice(Job->WorldN, D / Len, *Job)) return false;
	// the slice runs on a worker thread. The job stays in Jobs until it has completed (and Deinitialize
	// waits for stragglers), so the raw pointer outlives the task.
	FKfSliceJob* Raw = Job.Get();
	Job->Task = UE::Tasks::Launch(UE_SOURCE_LOCATION, [Raw]()
	{
		Raw->bOk = Kf::Slice(*Raw->Mesh, Raw->N, Raw->D, Raw->Opts, Raw->Result);
	});
	Jobs.Add(Job);
	return true;
}

bool UKfSliceSubsystem::SliceActor(AActor* Target, FVector Point, FVector Normal)
{
	const FVector N = Normal.GetSafeNormal();
	return RequestSlice(Target, N, FVector::DotProduct(N, Point));
}

void UKfSliceSubsystem::Tick(float Dt)
{
	ProcessJobs();
	EnforcePieceLimit();
	LastLoopsAge += Dt;
	if ((bShowCuts || UKfSlicerSettings::Get().bShowCuts) && LastLoopsAge < 1.5f)
	{
		for (const TArray<FVector>& L : LastLoopsWorld)
			for (int32 i = 0; i < L.Num(); ++i)
				DrawDebugLine(GetWorld(), L[i], L[(i + 1) % L.Num()], FColor(255, 200, 40), false, -1.f, 0, 1.2f);
	}
}

void UKfSliceSubsystem::ProcessJobs()
{
	// frame budget: commit finished jobs (spawning meshes and physics bodies is game-thread work) for
	// at most CommitBudgetMs per frame, but always at least one so nothing starves
	const double Budget = UKfSlicerSettings::Get().CommitBudgetMs;
	const double Start = KfNowMs();
	int32 Done = 0;
	for (int32 i = 0; i < Jobs.Num();)
	{
		FKfSliceJobPtr Job = Jobs[i];
		if (!Job->Task.IsCompleted()) { ++i; continue; }
		if (Done > 0 && KfNowMs() - Start > Budget) break;
		Jobs.RemoveAt(i);
		AActor* T = Job->Target.Get();
		IKfSliceable* S = AsSliceable(T);
		if (!S) continue; // target went away while its job was running
		const double C0 = KfNowMs();
		const FString Name = T->GetClass()->GetName();
		{ KF_PROF(Commit); S->KfApplySlice(*Job); }
		++Done;
		if (!Job->bOk) continue;
		Stats.Cuts++;
		Stats.LastFragments = Job->Result.Stats.Fragments;
		Stats.LastTrisIn = Job->Result.Stats.TrisIn;
		Stats.LastTrisOut = Job->Result.Stats.TrisOut;
		Stats.LastLoops = Job->Result.Stats.Loops;
		Stats.LastHoles = Job->Result.Stats.Holes;
		Stats.LastRepaired = Job->Result.Stats.Repaired;
		Stats.LastSliceMs = Job->Result.Stats.MsTotal;
		Stats.LastLatencyMs = KfNowMs() - Job->RequestTime;
		Stats.LastCommitMs = KfNowMs() - C0;
		Stats.LastTarget = Name;
		LastCutWorldN = Job->WorldN;
		LastLoopsWorld.Reset();
		for (const TArray<FVector3f>& L : Job->Result.DebugLoops)
		{
			TArray<FVector>& W = LastLoopsWorld.AddDefaulted_GetRef();
			for (const FVector3f& P : L) W.Add(Job->CutToWorld.TransformPosition(FVector(P)));
		}
		LastLoopsAge = 0;
		OnSliced.Broadcast(T, Job->Result.Stats.Fragments, Job->WorldN);
	}
	Stats.Pending = Jobs.Num();
}

// ------------------------------------------------------------------- pieces
AKfDebris* UKfSliceSubsystem::SpawnPiece(const FFragment& Fr, const FTransform& CutToWorld, const FVector& Velocity, const FVector& AngularVelocity, bool bFresh, bool bSimulate)
{
	KF_PROF(SpawnPiece);
	const FTransform Xf(CutToWorld.GetRotation(), CutToWorld.TransformPosition(FVector(Fr.Com)));
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AKfDebris* D = GetWorld()->SpawnActor<AKfDebris>(AKfDebris::StaticClass(), Xf, P);
	if (!D) return nullptr;
	D->InitPiece(MakeShared<FSlMesh, ESPMode::ThreadSafe>(Fr.Mesh), Fr.Hull, Fr.Volume, bFresh, bSimulate);
	if (bSimulate)
	{
		D->Mesh->SetPhysicsLinearVelocity(Velocity);
		D->Mesh->SetPhysicsAngularVelocityInRadians(AngularVelocity);
	}
	OnPieceSpawned.Broadcast(D);
	return D;
}

AKfDebris* UKfSliceSubsystem::SpawnMesh(FSlMesh&& Mesh, const FTransform& Xf, bool bSimulate)
{
	const FFragment Fr = MakeRigidFragment(MoveTemp(Mesh));
	return SpawnPiece(Fr, FTransform(Xf.GetRotation(), Xf.GetLocation()), FVector::ZeroVector, FVector::ZeroVector, false, bSimulate);
}

void UKfSliceSubsystem::NotePiece(AKfDebris* D) { Pieces.Add(D); }

int32 UKfSliceSubsystem::NumPieces() const
{
	int32 N = 0;
	for (const TWeakObjectPtr<AKfDebris>& W : Pieces) N += W.IsValid() ? 1 : 0;
	return N;
}

void UKfSliceSubsystem::EnforcePieceLimit()
{
	Pieces.RemoveAll([](const TWeakObjectPtr<AKfDebris>& W) { return !W.IsValid(); });
	Stats.Pieces = Pieces.Num();
	const UKfSlicerSettings& Set = UKfSlicerSettings::Get();
	if (Pieces.Num() <= Set.MaxPieces) return;
	// unbounded debris would sink the frame rate: remove small and old pieces first, big ones last
	const double Large = Set.LargePieceVolume;
	Pieces.Sort([Large](const TWeakObjectPtr<AKfDebris>& A, const TWeakObjectPtr<AKfDebris>& B)
	{
		const bool LA = A->GetVolume() > Large, LB = B->GetVolume() > Large;
		return LA != LB ? LB : A->Age > B->Age;
	});
	const int32 Excess = Pieces.Num() - Set.MaxPieces;
	for (int32 i = 0; i < Excess; ++i) if (Pieces[i].IsValid() && !Pieces[i]->bKeepAlive) Pieces[i]->Destroy();
}

// ------------------------------------------------------------------- materials
int32 UKfSliceSubsystem::RegisterMaterial(UMaterialInterface* Surface, UMaterialInterface* Interior)
{
	if (Interior == Surface) Interior = nullptr;
	const TPair<TObjectKey<UMaterialInterface>, TObjectKey<UMaterialInterface>> Key(Surface, Interior);
	if (const int32* Id = MaterialIds.Find(Key)) return *Id;
	int32 InteriorId = -1;
	if (Interior) InteriorId = RegisterMaterial(Interior, nullptr);
	const int32 Id = Materials.Add(Surface);
	InteriorOf.SetNum(Materials.Num());
	InteriorOf[Id] = InteriorId;
	MaterialIds.Add(Key, Id);
	return Id;
}

void UKfSliceSubsystem::SetMaterialTable(const TArray<UMaterialInterface*>& InMaterials, const TArray<int32>& InInteriorOf, const TArray<int32>& InAccessories)
{
	Materials.Reset();
	MaterialIds.Reset();
	for (UMaterialInterface* M : InMaterials) Materials.Add(M);
	InteriorOf = InInteriorOf;
	InteriorOf.SetNum(Materials.Num());
	for (int32 i = InInteriorOf.Num(); i < InteriorOf.Num(); ++i) InteriorOf[i] = -1;
	Accessories = InAccessories;
}

UMaterialInterface* UKfSliceSubsystem::MaterialFor(int32 Id) const
{
	return Materials.IsValidIndex(Id) && Materials[Id] ? Materials[Id].Get() : UMaterial::GetDefaultMaterial(MD_Surface);
}

UMaterialInterface* UKfSliceSubsystem::MaterialFor(const UObject* Ctx, int32 Id)
{
	const UKfSliceSubsystem* S = Get(Ctx);
	return S ? S->MaterialFor(Id) : UMaterial::GetDefaultMaterial(MD_Surface);
}

void UKfSliceSubsystem::FillOptions(FSliceOptions& Opts) const
{
	Opts.InteriorOf = InteriorOf;
	Opts.AccessoryMaterials = Accessories;
	Opts.CapUVScale = UKfSlicerSettings::Get().CapUVScale;
}
