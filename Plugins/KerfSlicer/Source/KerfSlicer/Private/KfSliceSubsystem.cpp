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
#include "Materials/MaterialInstanceDynamic.h"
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
	Records.Reset();
	PieceOwner.Reset();
	Flights.Reset();
	FlightRecords.Reset();
	FlightT = -1.f;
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
	TickRewind(Dt);
	ProcessJobs();
	PruneRecords();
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
		// remember the cut for the rewind: what was cut and where (the pieces join it as they spawn)
		FCutRecord Rec;
		bool bRecord = false;
		if (AKfDebris* Dp = Cast<AKfDebris>(T))
		{
			if (Job->bOk && Dp->GetSharedGeometry().IsValid())
			{
				bRecord = true;
				Rec.bPiece = true;
				Rec.Geo = Dp->GetSharedGeometry();
				Rec.Hull = Dp->GetHull();
				Rec.Volume = Dp->GetVolume();
				Rec.Xf = Job->CutToWorld;        // its pieces were placed from this transform
				Rec.bSimulating = Dp->Mesh->IsSimulatingPhysics();
				Rec.bPiecesSimulate = Dp->bPiecesSimulate;
				Rec.Tags = Dp->Tags;
				if (const FIntPoint* Own = PieceOwner.Find(Dp)) { Rec.Parent = Own->X; Rec.ParentSlot = Own->Y; }
			}
		}
		else if (Job->bOk && S->KfCanRestoreWhole())
		{
			bRecord = true;
			Rec.Anchor = S->KfRewindAnchor();
		}
		if (bRecord) { Rec.Source = T; Rec.Id = NextRecordId++; Recording = &Rec; }
		{ KF_PROF(Commit); S->KfApplySlice(*Job); }
		Recording = nullptr;
		if (bRecord)
		{
			if (Rec.bPiece) PieceOwner.Remove(T);   // it went: its pieces stand for it now
			// a character that did not survive its own cut cannot be made whole: its pieces are just pieces
			if (Rec.Pieces.Num() > 0 && (Rec.bPiece || (IsValid(T) && !T->IsActorBeingDestroyed())))
			{
				const int32 Id = Rec.Id;
				const FCutRecord& Added = Records[Records.Add(MoveTemp(Rec))];
				for (int32 k = 0; k < Added.Pieces.Num(); ++k) if (Added.Pieces[k].IsValid()) PieceOwner.Add(Added.Pieces[k].Get(), FIntPoint(Id, k));
			}
		}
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
	if (Recording) { Recording->Pieces.Add(D); Recording->Birth.Add(D->GetActorTransform()); }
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

// ------------------------------------------------------------------- rewind
UKfSliceSubsystem::FCutRecord* UKfSliceSubsystem::FindRecord(int32 Id)
{
	return Id == INDEX_NONE ? nullptr : Records.FindByPredicate([Id](const FCutRecord& R) { return R.Id == Id; });
}

const UKfSliceSubsystem::FCutRecord* UKfSliceSubsystem::FindRecord(int32 Id) const
{
	return Id == INDEX_NONE ? nullptr : Records.FindByPredicate([Id](const FCutRecord& R) { return R.Id == Id; });
}

int32 UKfSliceSubsystem::RootOf(int32 Id) const
{
	for (int32 Guard = 0; Guard < 4096; ++Guard)
	{
		const FCutRecord* R = FindRecord(Id);
		if (!R) return INDEX_NONE;
		if (!FindRecord(R->Parent)) return Id;
		Id = R->Parent;
	}
	return INDEX_NONE;
}

FKfRewindFamily UKfSliceSubsystem::FamilyOfRecord(int32 Id) const
{
	FKfRewindFamily F;
	const FCutRecord* Root = FindRecord(RootOf(Id));
	if (!Root) return F;
	if (Root->bPiece) F.Root = Root->Id;
	else F.Whole = Root->Source;
	return F;
}

bool UKfSliceSubsystem::InFamily(const FCutRecord& R, const FKfRewindFamily& F) const
{
	const FCutRecord* Root = FindRecord(RootOf(R.Id));
	if (!Root) return false;
	if (F.Whole.IsValid()) return !Root->bPiece && Root->Source == F.Whole;
	return Root->bPiece && Root->Id == F.Root;
}

FKfRewindFamily UKfSliceSubsystem::RewindFamilyOf(AActor* Actor) const
{
	if (!Actor) return FKfRewindFamily();
	if (const FIntPoint* Own = PieceOwner.Find(Actor)) return FamilyOfRecord(Own->X);
	for (const FCutRecord& R : Records)
		if (!R.bPiece && R.Source.Get() == Actor) { FKfRewindFamily F; F.Whole = Actor; return F; }
	return FKfRewindFamily();
}

FKfRewindFamily UKfSliceSubsystem::RewindFamilyNear(const FVector& O, const FVector& Dir, double MaxDist, double Radius, const AActor* Ignore) const
{
	const FVector D = Dir.GetSafeNormal();
	double HitT = MaxDist;
	if (AActor* Hit = RayFirst(O, D, MaxDist, HitT, Ignore))
	{
		const FKfRewindFamily F = RewindFamilyOf(Hit);
		if (F.IsSet()) return F;
	}
	// nothing of a family right under the ray: the nearest piece (or character) beside it
	double Best = Radius;
	int32 BestRecord = INDEX_NONE;
	auto Consider = [&](const FVector& P, double Size, int32 RecordId)
	{
		const double T = FVector::DotProduct(P - O, D);
		if (T <= 0.0 || T > MaxDist) return;
		const double Off = FMath::Max(0.0, FVector::Dist(P, O + D * T) - Size);
		if (Off < Best) { Best = Off; BestRecord = RecordId; }
	};
	for (const FCutRecord& R : Records)
	{
		for (const TWeakObjectPtr<AKfDebris>& W : R.Pieces)
			if (const AKfDebris* Pc = W.Get(); Pc && Pc != Ignore && !Pc->bRewinding) Consider(Pc->GetActorLocation(), Pc->KfBounds().GetExtent().Size() * 0.5, R.Id);
		if (!R.bPiece)
			if (AActor* Src = R.Source.Get(); Src && Src != Ignore)
				if (IKfSliceable* S = AsSliceable(Src)) Consider(S->KfRewindAnchor(), 40.0, R.Id);
	}
	return BestRecord == INDEX_NONE ? FKfRewindFamily() : FamilyOfRecord(BestRecord);
}

int32 UKfSliceSubsystem::RewindCutsLeft(const FKfRewindFamily& F) const
{
	if (!F.IsSet()) return 0;
	int32 N = 0;
	for (const FCutRecord& R : Records) N += InFamily(R, F) ? 1 : 0;
	return N;
}

void UKfSliceSubsystem::ForgetRecord(int32 Id)
{
	for (auto It = PieceOwner.CreateIterator(); It; ++It) if (It->Value.X == Id) It.RemoveCurrent();
	for (FCutRecord& R : Records) if (R.Parent == Id) { R.Parent = INDEX_NONE; R.ParentSlot = INDEX_NONE; }
	Records.RemoveAll([Id](const FCutRecord& R) { return R.Id == Id; });
}

void UKfSliceSubsystem::PruneRecords()
{
	// a character that went (killed and baked, removed by the game) takes its cuts with it
	TArray<int32> Gone;
	for (const FCutRecord& R : Records)
		if (!R.bPiece && !R.Source.IsValid() && !FlightRecords.Contains(R.Id)) Gone.Add(R.Id);
	for (int32 Id : Gone) ForgetRecord(Id);
	// only so many are kept: the oldest go first (their pieces stay as they are)
	const int32 Max = FMath::Max(0, UKfSlicerSettings::Get().MaxCutRecords);
	for (int32 i = 0; Records.Num() > Max && i < Records.Num();)
	{
		if (FlightRecords.Contains(Records[i].Id)) { ++i; continue; }
		ForgetRecord(Records[i].Id);
	}
}

bool UKfSliceSubsystem::RewindStep(const FKfRewindFamily& F)
{
	if (IsRewinding() || !F.IsSet()) return false;
	PruneRecords();
	TArray<int32> Fam;
	for (const FCutRecord& R : Records) if (InFamily(R, F)) Fam.Add(R.Id);
	if (Fam.Num() == 0) return false;
	// cuts of loose pieces first, newest first: a cut is ready once nothing cut out of its pieces is left
	// to undo. Every ready cut goes in the same step (they share no pieces).
	TArray<int32> Step;
	for (int32 Id : Fam)
	{
		const FCutRecord* R = FindRecord(Id);
		if (!R->bPiece) continue;
		bool bLeaf = true;
		for (int32 Other : Fam) if (FindRecord(Other)->Parent == Id) { bLeaf = false; break; }
		if (bLeaf) Step.Add(Id);
	}
	AActor* Whole = nullptr;
	if (Step.Num() == 0)
	{
		// only the character's own cuts are left: all its pieces fly back at once and it is made whole
		Whole = F.Whole.Get();
		const IKfSliceable* S = AsSliceable(Whole);
		if (!S || !S->KfCanRestoreWhole()) return false;
		for (int32 Id : Fam) if (!FindRecord(Id)->bPiece) Step.Add(Id);
	}
	// nothing in the step may be in the middle of being cut
	for (int32 Id : Step)
		for (const TWeakObjectPtr<AKfDebris>& W : FindRecord(Id)->Pieces)
			if (W.IsValid() && W->IsBusy()) return false;
	const UKfSlicerSettings& Set = UKfSlicerSettings::Get();
	if (!GlowMat)
		if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/EmissiveMeshMaterial.EmissiveMeshMaterial")))
			GlowMat = UMaterialInstanceDynamic::Create(Base, this);
	if (GlowMat) GlowMat->SetVectorParameterValue(TEXT("Color"), Set.RewindGlow);
	Flights.Reset();
	FVector Sum = FVector::ZeroVector;
	for (int32 Id : Step)
	{
		const FCutRecord* R = FindRecord(Id);
		for (int32 k = 0; k < R->Pieces.Num(); ++k)
		{
			AKfDebris* D = R->Pieces[k].Get();
			if (!D) continue;
			FFlight& Fl = Flights.AddDefaulted_GetRef();
			Fl.Piece = D; Fl.From = D->GetActorTransform(); Fl.Record = Id; Fl.Slot = k;
			D->bRewinding = true;
			D->bKeepAlive = true;   // the piece limit leaves it alone while it flies
			D->Mesh->SetSimulatePhysics(false);
			D->Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			D->SetOverrideMaterial(GlowMat);
			Sum += Fl.From.GetLocation();
		}
	}
	FlightRecords = Step;
	FlightWhole = Whole;
	FlightT = 0.f;
	FlightLen = FMath::Max(0.05f, Set.RewindSeconds);
	if (Flights.Num() > 0) RewindFocus = Sum / Flights.Num();
	else if (const FCutRecord* R = FindRecord(Step[0])) RewindFocus = R->bPiece ? R->Xf.GetLocation() : R->Anchor;
	return true;
}

void UKfSliceSubsystem::TickRewind(float Dt)
{
	if (FlightT < 0.f) return;
	FlightT += Dt;
	const float A = FMath::Clamp(FlightT / FlightLen, 0.f, 1.f);
	const float E = A * A * (3.f - 2.f * A);
	if (GlowMat) GlowMat->SetVectorParameterValue(TEXT("Color"), UKfSlicerSettings::Get().RewindGlow * (0.75f + 0.5f * FMath::Sin(FlightT * 40.f) * (1.f - A) + 0.6f * A));
	// a character's pieces find it where it is now: their places are kept relative to its anchor
	FVector Shift = FVector::ZeroVector;
	bool bShift = false;
	FVector Sum = FVector::ZeroVector;
	int32 N = 0;
	for (const FFlight& Fl : Flights)
	{
		AKfDebris* D = Fl.Piece.Get();
		const FCutRecord* R = FindRecord(Fl.Record);
		if (!D || !R || !R->Birth.IsValidIndex(Fl.Slot)) continue;
		FTransform To = R->Birth[Fl.Slot];
		if (!R->bPiece)
		{
			if (!bShift)
			{
				bShift = true;
				if (const IKfSliceable* S = AsSliceable(R->Source.Get())) Shift = S->KfRewindAnchor() - R->Anchor;
			}
			To.AddToTranslation(Shift);
		}
		const FVector P0 = Fl.From.GetLocation(), P1 = To.GetLocation();
		const double Lift = FMath::Min(60.0, FVector::Dist(P0, P1) * 0.15) * FMath::Sin(PI * A);   // a slight arc
		const FVector P = FMath::Lerp(P0, P1, (double)E) + FVector(0, 0, Lift);
		const FQuat Q = FQuat::Slerp(Fl.From.GetRotation(), To.GetRotation(), E);
		D->SetActorLocationAndRotation(P, Q, false, nullptr, ETeleportType::TeleportPhysics);
		Sum += P; ++N;
	}
	if (N > 0) RewindFocus = Sum / N;
	if (A >= 1.f) FinishRewind();
}

void UKfSliceSubsystem::FinishRewind()
{
	FlightT = -1.f;
	const TArray<FFlight> Fl = MoveTemp(Flights);
	const TArray<int32> Recs = MoveTemp(FlightRecords);
	Flights.Reset();
	FlightRecords.Reset();
	AActor* Whole = FlightWhole.Get();
	const bool bWholeStep = Recs.Num() > 0 && FindRecord(Recs[0]) && !FindRecord(Recs[0])->bPiece;
	FlightWhole = nullptr;
	auto RemovePieces = [&](int32 Id)
	{
		for (const FFlight& F : Fl)
			if (F.Record == Id)
				if (AKfDebris* D = F.Piece.Get()) { PieceOwner.Remove(D); D->Destroy(); }
	};
	TArray<AActor*> Restored;
	if (!bWholeStep)
	{
		for (int32 Id : Recs)
		{
			const FCutRecord* R = FindRecord(Id);
			if (!R || !R->Geo.IsValid()) continue;
			RemovePieces(Id);
			// the piece as it was, where it was cut
			FActorSpawnParameters P;
			P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AKfDebris* D = GetWorld()->SpawnActor<AKfDebris>(AKfDebris::StaticClass(), FTransform(R->Xf.GetRotation(), R->Xf.GetLocation()), P);
			if (D)
			{
				D->InitPiece(R->Geo, R->Hull, R->Volume, false, R->bSimulating);
				D->bPiecesSimulate = R->bPiecesSimulate;
				D->Tags = R->Tags;
				// it takes its old place among the pieces of the cut before
				if (FCutRecord* Q = FindRecord(R->Parent); Q && Q->Pieces.IsValidIndex(R->ParentSlot))
				{
					Q->Pieces[R->ParentSlot] = D;
					PieceOwner.Add(D, FIntPoint(Q->Id, R->ParentSlot));
				}
				Restored.Add(D);
			}
			for (auto It = PieceOwner.CreateIterator(); It; ++It) if (It->Value.X == Id) It.RemoveCurrent();
			Records.RemoveAll([Id](const FCutRecord& X) { return X.Id == Id; });
		}
	}
	else
	{
		IKfSliceable* S = AsSliceable(Whole);
		AActor* New = S && S->KfCanRestoreWhole() ? S->KfRestoreWhole() : nullptr;
		if (New)
		{
			for (int32 Id : Recs) { RemovePieces(Id); ForgetRecord(Id); }
			Restored.Add(New);
		}
		else
		{
			// it could not be made whole: its pieces drop where they are and are no longer its
			for (const FFlight& F : Fl)
				if (AKfDebris* D = F.Piece.Get())
				{
					D->bRewinding = false;
					D->bKeepAlive = false;
					D->Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
					D->Mesh->SetSimulatePhysics(true);
					D->SetOverrideMaterial(nullptr);
				}
			for (int32 Id : Recs) ForgetRecord(Id);
		}
	}
	for (AActor* A : Restored) OnRewound.Broadcast(A);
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
