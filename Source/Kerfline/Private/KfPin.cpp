// Kerfline - the pin (see KfPin.h).
#include "KfPin.h"
#include "KfBlood.h"
#include "KfDebris.h"
#include "KfHollow.h"
#include "KfPlayer.h"
#include "KfGrabComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "Engine/OverlapResult.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "PhysicsEngine/BodyInstance.h"
#include "ProceduralMeshComponent.h"

AKfPin::AKfPin()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;   // reads where the bodies ended up this frame
	Arcs = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Arcs"));
	Arcs->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Arcs->SetCastShadow(false);
	Arcs->bUseAsyncCooking = false;
	RootComponent = Arcs;
	Glow = CreateDefaultSubobject<UPointLightComponent>(TEXT("Glow"));
	Glow->SetupAttachment(Arcs);
	Glow->SetLightColor(FLinearColor(0.45f, 0.7f, 1.f));
	Glow->SetAttenuationRadius(420.f);
	Glow->SetCastShadows(false);
	Glow->SetIntensity(0.f);
	Glow->SetVisibility(false);
}

EKfPinSurface AKfPin::Classify(const FVector& N)
{
	if (N.Z > 0.7) return EKfPinSurface::Ground;     // up to a 45 degree slope is ground
	if (N.Z < -0.7) return EKfPinSurface::Ceiling;
	return EKfPinSurface::Wall;
}

const TCHAR* AKfPin::SurfaceName(EKfPinSurface S)
{
	switch (S)
	{
	case EKfPinSurface::Ground: return TEXT("the ground");
	case EKfPinSurface::Wall: return TEXT("the wall");
	case EKfPinSurface::Ceiling: return TEXT("the ceiling");
	default: return TEXT("nothing");
	}
}

UPrimitiveComponent* AKfPin::BodyOf(AActor* A)
{
	if (AKfHollow* H = Cast<AKfHollow>(A)) return H->IsRagdoll() ? H->Ragdoll.Get() : nullptr;
	if (AKfDebris* D = Cast<AKfDebris>(A)) return D->Mesh;
	UPrimitiveComponent* P = A ? Cast<UPrimitiveComponent>(A->GetRootComponent()) : nullptr;
	return P && P->IsSimulatingPhysics() ? P : nullptr;
}

void AKfPin::BodiesOf(UPrimitiveComponent* C, TArray<FBodyInstance*>& Out)
{
	Out.Reset();
	if (USkeletalMeshComponent* Sk = Cast<USkeletalMeshComponent>(C))
	{
		for (FBodyInstance* B : Sk->Bodies) if (B && B->IsValidBodyInstance()) Out.Add(B);
	}
	else if (C)
		if (FBodyInstance* B = C->GetBodyInstance(); B && B->IsValidBodyInstance()) Out.Add(B);
}

AKfPin* AKfPin::Hurl(AActor* Target, const FVector& Aim, AActor* Thrower)
{
	UPrimitiveComponent* C = BodyOf(Target);
	if (!C || !Target->GetWorld()) return nullptr;
	// straight at the crosshair, fast, lifted just enough that gravity brings it down there
	const FVector From = C->Bounds.Origin;
	const FVector Dir = (Aim - From).GetSafeNormal();
	if (Dir.IsNearlyZero()) return nullptr;
	const double Tof = FVector::Dist(Aim, From) / HurlSpeed;
	FVector V = Dir * HurlSpeed;
	V.Z -= 0.5 * Target->GetWorld()->GetGravityZ() * Tof;
	TArray<FBodyInstance*> Bodies;
	BodiesOf(C, Bodies);
	for (FBodyInstance* B : Bodies)
	{
		B->SetEnableGravity(true);
		B->SetLinearVelocity(V, false);
		B->SetAngularVelocityInRadians(FMath::VRand() * FMath::DegreesToRadians(120.f), false);
	}
	C->WakeAllRigidBodies();
	FActorSpawnParameters Sp;
	Sp.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AKfPin* Pin = Target->GetWorld()->SpawnActor<AKfPin>(AKfPin::StaticClass(), FTransform(From), Sp);
	if (!Pin) return nullptr;
	Pin->Target = Target;
	Pin->Thrower = Thrower;
	Pin->Comp = C;
	Pin->HurlDir = Dir;
	Pin->StartSpeed = V.Size();
	Pin->ArcMat = UMaterialInstanceDynamic::Create(LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/EmissiveMeshMaterial.EmissiveMeshMaterial")), Pin);
	if (Pin->ArcMat) Pin->ArcMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.5f, 0.78f, 1.f) * 40.f);
	return Pin;
}

bool AKfPin::Follow()
{
	UPrimitiveComponent* Now = BodyOf(Target.Get());
	if (!Now) return false;
	if (Now != Comp.Get())
	{
		// a pinned corpse cut apart: what is left of it is held where it is now
		Comp = Now;
		if (State == EState::Pinned) Pin();
	}
	return true;
}

void AKfPin::Announce(const FString& What) const
{
	if (AKfPlayer* P = Cast<AKfPlayer>(Thrower.Get())) P->LastAction = What;
}

void AKfPin::Land(const FVector& Point, const FVector& Normal, const FVector& Vel)
{
	Surface = Classify(Normal);
	SurfPoint = Point;
	SurfNormal = Normal;
	if (Surface == EKfPinSurface::Wall)
	{
		// a low face (a rail, a kerb, the lip of the platform) is part of the ground it stands on
		FCollisionQueryParams Q(SCENE_QUERY_STAT(KfPinGround), false, Target.Get());
		Q.AddIgnoredActor(Thrower.Get());
		FHitResult G;
		const FVector From = Point + Normal * 25.0 + FVector(0, 0, 10);
		if (GetWorld()->LineTraceSingleByObjectType(G, From, From - FVector(0, 0, 120), FCollisionObjectQueryParams(ECC_WorldStatic), Q)
			&& G.ImpactNormal.Z > 0.7 && Point.Z - G.ImpactPoint.Z < 45.0)
		{
			Surface = EKfPinSurface::Ground;
			SurfPoint = G.ImpactPoint;
			SurfNormal = G.ImpactNormal;
		}
	}
	UE_LOG(LogTemp, Display, TEXT("KFPIN landed on %s (normal %s, hit normal %s)"), SurfaceName(Surface), *SurfNormal.ToCompactString(), *Normal.ToCompactString());
	State = EState::Landing;
	LandT = 0;
	KfBlood::Hit(this, Point + Normal * 20.0, Vel, 1.f, Target.Get());   // it lands hard
}

void AKfPin::Pin()
{
	UPrimitiveComponent* C = Comp.Get();
	TArray<FBodyInstance*> Bodies;
	BodiesOf(C, Bodies);
	Hold.Reset();
	for (FBodyInstance* B : Bodies)
	{
		// held where it is, pressed a little into the surface it hit
		const FVector P = B->GetUnrealWorldTransform().GetLocation();
		const double Off = FVector::DotProduct(P - SurfPoint, SurfNormal);
		Hold.Add(P - SurfNormal * FMath::Clamp(Off * 0.15, 0.0, 6.0));
		B->SetEnableGravity(false);
		B->SetLinearVelocity(FVector::ZeroVector, false);
		B->SetAngularVelocityInRadians(B->GetUnrealWorldAngularVelocityInRadians() * 0.2f, false);
	}
	if (C) C->WakeAllRigidBodies();
	if (State != EState::Pinned)
	{
		State = EState::Pinned;
		T = 0;
		Glow->SetVisibility(true);
		Announce(FString::Printf(TEXT("Pinned to %s (%.0f s)"), SurfaceName(Surface), HoldTime));
	}
}

void AKfPin::Release(bool bDrop)
{
	UPrimitiveComponent* C = Comp.Get();
	TArray<FBodyInstance*> Bodies;
	BodiesOf(C, Bodies);
	for (FBodyInstance* B : Bodies)
	{
		B->SetEnableGravity(true);
		// off the wall: a nudge away from the surface, and down it goes
		if (bDrop) B->SetLinearVelocity(SurfNormal * (Surface == EKfPinSurface::Ground ? 0.0 : 60.0), false);
	}
	if (C) C->WakeAllRigidBodies();
	Hold.Reset();
	Arcs->ClearAllMeshSections();
	ArcVerts = 0;
	Glow->SetVisibility(false);
	if (bDrop) Announce(TEXT("The lightning dies: it drops"));
	Destroy();
}

void AKfPin::EndPlay(const EEndPlayReason::Type Reason)
{
	// gone some other way while holding: let the body go
	if (State == EState::Pinned && !Hold.IsEmpty())
	{
		TArray<FBodyInstance*> Bodies;
		BodiesOf(Comp.Get(), Bodies);
		for (FBodyInstance* B : Bodies) B->SetEnableGravity(true);
		if (UPrimitiveComponent* C = Comp.Get()) C->WakeAllRigidBodies();
		Hold.Reset();
	}
	Super::EndPlay(Reason);
}

float AKfPin::GlowIntensity() const
{
	return Glow && Glow->IsVisible() ? Glow->Intensity : 0.f;
}

void AKfPin::Tick(float Dt)
{
	Super::Tick(Dt);
	if (!Follow()) { Destroy(); return; }
	UPrimitiveComponent* C = Comp.Get();
	TArray<FBodyInstance*> Bodies;
	BodiesOf(C, Bodies);
	if (Bodies.Num() == 0) { Destroy(); return; }
	const FVector Center = C->Bounds.Origin;
	T += Dt;

	if (State == EState::Flying)
	{
		if (T > FlightTime) { Destroy(); return; }   // struck nothing to pin it to
		FVector V = FVector::ZeroVector;
		for (FBodyInstance* B : Bodies) V += B->GetUnrealWorldVelocity() / Bodies.Num();
		const double Speed = V.Size();
		FCollisionQueryParams Q(SCENE_QUERY_STAT(KfPin), false, Target.Get());
		Q.AddIgnoredActor(Thrower.Get());
		Q.AddIgnoredActor(this);
		// the level ahead of it
		const double Rad = FMath::Clamp(C->Bounds.SphereRadius * 0.3, 12.0, 40.0);
		FHitResult H;
		const FVector Ahead = (Speed > 50.0 ? V / Speed : HurlDir) * (Speed * Dt * 2.0 + 30.0);
		if (GetWorld()->SweepSingleByObjectType(H, Center, Center + Ahead, FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeSphere((float)Rad), Q))
		{
			Land(FVector(H.ImpactPoint), FVector(H.ImpactNormal), V);
			return;
		}
		// it was stopped by something the sweep missed (it slowed sharply): find the surface by it
		if (T > 0.12f && Speed < StartSpeed * 0.3)
		{
			for (const FVector& D : { HurlDir, FVector(0, 0, -1), -HurlDir })
				if (GetWorld()->LineTraceSingleByObjectType(H, Center, Center + D * (C->Bounds.SphereRadius + 80.0), FCollisionObjectQueryParams(ECC_WorldStatic), Q))
				{
					Land(FVector(H.ImpactPoint), FVector(H.ImpactNormal), V);
					return;
				}
			Destroy();
			return;
		}
		// a Hollow in the way is knocked flat by it on the way through
		TArray<FOverlapResult> Hits;
		if (GetWorld()->OverlapMultiByObjectType(Hits, Center, FQuat::Identity, FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeSphere((float)(C->Bounds.SphereRadius * 0.5 + 20.0)), Q))
			for (const FOverlapResult& O : Hits)
				if (AKfHollow* Hl = Cast<AKfHollow>(O.GetActor()); Hl && Hl != Target.Get() && !Hl->IsDead() && !Struck.Contains(Hl))
				{
					Struck.Add(Hl);
					Hl->KnockBack(V * 0.5, 35.f);
				}
		return;
	}

	if (State == EState::Landing)
	{
		// a moment for it to slam into the surface and splay, then the current takes hold
		LandT += Dt;
		if (LandT >= 0.07f) Pin();
		return;
	}

	// pinned: grabbed again, it is the grab's now
	if (const AKfPlayer* P = Cast<AKfPlayer>(Thrower.Get()); P && P->Grabber && P->Grabber->GetHeld() == Target.Get()) { Hold.Reset(); State = EState::Landing; Destroy(); return; }
	if (T >= HoldTime) { Release(true); return; }
	if (Hold.Num() != Bodies.Num()) Pin();   // bodies changed under it
	// every body pulled back to where it is held; the current makes them jerk now and then
	TwitchTimer -= Dt;
	const bool bTwitch = TwitchTimer <= 0.f;
	if (bTwitch) TwitchTimer = FMath::FRandRange(0.08f, 0.22f);
	for (int32 i = 0; i < Bodies.Num(); ++i)
	{
		FBodyInstance* B = Bodies[i];
		const FVector P = B->GetUnrealWorldTransform().GetLocation();
		FVector V = ((Hold[i] - P) * 14.0).GetClampedToMaxSize(700.0);
		if (bTwitch && FMath::FRand() < 0.35f) V += FMath::VRand() * FMath::FRandRange(40.f, 110.f);
		B->SetLinearVelocity(V, false);
		B->SetAngularVelocityInRadians(B->GetUnrealWorldAngularVelocityInRadians() * FMath::Exp(-6.f * Dt), false);
	}
	// the lightning: re-formed every few frames; sparser as it dies
	const float Left = HoldTime - T;
	const float Density = Left < 1.5f ? FMath::Max(0.15f, Left / 1.5f) : 1.f;
	ArcTimer -= Dt;
	if (ArcTimer <= 0.f)
	{
		ArcTimer = FMath::FRandRange(0.035f, 0.08f);
		BuildArcs(Density);
	}
	Glow->SetWorldLocation(Center + SurfNormal * 30.0);
	Glow->SetIntensity((FMath::FRand() < 0.15f ? 4000.f : FMath::FRandRange(9000.f, 20000.f)) * Density);
}

void AKfPin::BuildArcs(float Density)
{
	UPrimitiveComponent* C = Comp.Get();
	TArray<FBodyInstance*> Bodies;
	BodiesOf(C, Bodies);
	// points on the body: its bone bodies, or for a single piece, points spread through its box
	TArray<FVector> Pts;
	if (Bodies.Num() > 1) for (FBodyInstance* B : Bodies) Pts.Add(B->GetUnrealWorldTransform().GetLocation());
	else
	{
		const FBox Bx = C->Bounds.GetBox();
		for (int32 i = 0; i < 10; ++i) Pts.Add(FMath::RandPointInBox(Bx.ExpandBy(-Bx.GetExtent() * 0.25)));
	}
	if (Pts.Num() < 2) { Arcs->ClearAllMeshSections(); ArcVerts = 0; return; }
	FVector Cam = Pts[0] + FVector(0, 0, 500);
	if (const APlayerController* PC = GetWorld()->GetFirstPlayerController(); PC && PC->PlayerCameraManager) Cam = PC->PlayerCameraManager->GetCameraLocation();

	TArray<FVector> V;
	TArray<int32> Tri;
	const FVector Origin = GetActorLocation();
	// one jagged arc from A to B, drawn as a strip facing the camera (both windings: seen from either side)
	auto Arc = [&](const FVector& A, const FVector& B, double Width)
	{
		const double Len = FVector::Dist(A, B);
		if (Len < 4.0) return;
		const FVector Dir = (B - A) / Len;
		FVector U, W;
		Dir.FindBestAxisVectors(U, W);
		const int32 N = FMath::Clamp(FMath::RoundToInt(Len / 7.0), 4, 16);
		const double Amp = FMath::Clamp(Len * 0.16, 2.5, 22.0);
		TArray<FVector> Line;
		for (int32 k = 0; k <= N; ++k)
		{
			const double S = (double)k / N;
			const double Env = FMath::Sin(S * PI);   // the ends stay put, the middle wanders
			Line.Add(FMath::Lerp(A, B, S) + (U * FMath::FRandRange(-1.f, 1.f) + W * FMath::FRandRange(-1.f, 1.f)) * Amp * Env);
		}
		const int32 Base = V.Num();
		for (int32 k = 0; k <= N; ++k)
		{
			const FVector Tan = (Line[FMath::Min(k + 1, N)] - Line[FMath::Max(k - 1, 0)]).GetSafeNormal();
			FVector Side = FVector::CrossProduct(Tan, (Cam - Line[k]).GetSafeNormal());
			Side = Side.IsNearlyZero() ? U : Side.GetSafeNormal();
			const double Wk = Width * (0.55 + 0.45 * FMath::Sin((double)k / N * PI));
			V.Add(Line[k] - Side * Wk * 0.5 - Origin);
			V.Add(Line[k] + Side * Wk * 0.5 - Origin);
		}
		for (int32 k = 0; k < N; ++k)
		{
			const int32 I = Base + k * 2;
			Tri.Append({ I, I + 2, I + 1, I + 1, I + 2, I + 3 });
			Tri.Append({ I, I + 1, I + 2, I + 1, I + 3, I + 2 });
		}
	};
	// crawling over the body
	const int32 Crawl = FMath::Max(1, FMath::RoundToInt(6 * Density));
	for (int32 a = 0; a < Crawl; ++a)
	{
		const FVector& A = Pts[FMath::RandRange(0, Pts.Num() - 1)];
		const FVector& B = Pts[FMath::RandRange(0, Pts.Num() - 1)];
		if (FVector::Dist(A, B) > 140.0) continue;
		Arc(A, B, FMath::FRandRange(3.5f, 6.f));
		if (FMath::FRand() < 0.4f) Arc(FMath::Lerp(A, B, 0.5), FMath::Lerp(A, B, 0.5) + FMath::VRand() * FMath::FRandRange(15.f, 35.f), 2.5);   // a spark off it
	}
	// and down into the surface that holds it
	const int32 Anchor = FMath::Max(1, FMath::RoundToInt(5 * Density));
	for (int32 a = 0; a < Anchor; ++a)
	{
		const FVector& A = Pts[FMath::RandRange(0, Pts.Num() - 1)];
		const double Off = FVector::DotProduct(A - SurfPoint, SurfNormal);
		if (Off > 160.0) continue;
		FVector U, W;
		SurfNormal.FindBestAxisVectors(U, W);
		const FVector OnSurf = A - SurfNormal * (Off - 0.5) + (U * FMath::FRandRange(-1.f, 1.f) + W * FMath::FRandRange(-1.f, 1.f)) * FMath::FRandRange(10.f, 45.f);
		Arc(A, OnSurf, FMath::FRandRange(4.f, 7.f));
	}
	ArcVerts = V.Num();
	if (V.Num() == 0) { Arcs->ClearAllMeshSections(); return; }
	Arcs->CreateMeshSection_LinearColor(0, V, Tri, {}, {}, {}, {}, false);
	if (ArcMat) Arcs->SetMaterial(0, ArcMat);
}
