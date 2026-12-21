// Kerf Slicer - kinetic grab.
#include "KfGrabComponent.h"
#include "KfDebris.h"
#include "KfSliceSubsystem.h"
#include "KfView.h"
#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "GameFramework/HUD.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "ProceduralMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "PhysicsEngine/BodyInstance.h"

namespace
{
	// every simulated body of a ragdoll moves together; anything else is one body
	void SetAllVelocity(UPrimitiveComponent* M, const FVector& V)
	{
		if (USkeletalMeshComponent* Sk = Cast<USkeletalMeshComponent>(M)) Sk->SetAllPhysicsLinearVelocity(V);
		else M->SetPhysicsLinearVelocity(V);
	}
}
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"

UKfGrabComponent::UKfGrabComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	bAutoActivate = true;
}

void UKfGrabComponent::Deactivate()
{
	Release(false);
	Target = nullptr;
	Super::Deactivate();
}

void UKfGrabComponent::BeginPlay()
{
	Super::BeginPlay();
	HudHandle = AHUD::OnHUDPostRender.AddUObject(this, &UKfGrabComponent::PostRenderHUD);
}

void UKfGrabComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	AHUD::OnHUDPostRender.Remove(HudHandle);
	if (AKfDebris* D = Cast<AKfDebris>(Held.Get())) D->bKeepAlive = bHeldKeepAlive;
	Held = nullptr;
	HeldComp = nullptr;
	for (const FPasser& P : Passers) if (UPrimitiveComponent* C = P.Comp.Get()) C->SetCollisionResponseToChannel(ECC_Pawn, P.Was);
	Passers.Reset();
	for (FStream& S : Streams) FadeOut(S.C.Get());
	Streams.Reset();
	FadeOut(HeldFx.Get());
	for (FThrown& Th : Thrown) FadeOut(Th.Fx.Get());
	Super::EndPlay(Reason);
}

UPrimitiveComponent* UKfGrabComponent::BodyOf(AActor* A, const FVector& Point, FName& OutBone) const
{
	OutBone = NAME_None;
	if (AKfDebris* D = Cast<AKfDebris>(A))
	{
		const FKfGrabTuning& T = GetTuning();
		return D->Mesh && (T.MaxVolume <= 0 || D->GetVolume() <= T.MaxVolume) ? D->Mesh : nullptr;
	}
	UKfSliceSubsystem* Sub = UKfSliceSubsystem::Get(this);
	IKfSliceable* S = Sub ? Sub->AsSliceable(A) : nullptr;
	UPrimitiveComponent* M = S ? S->KfGrabBody(Point, OutBone) : nullptr;
	return M && M->GetBodyInstance(OutBone) ? M : nullptr;
}

FVector UKfGrabComponent::GetHeldLocation() const
{
	const UPrimitiveComponent* M = HeldComp.Get();
	const FBodyInstance* B = M && Held.IsValid() ? M->GetBodyInstance(HeldBone) : nullptr;
	return B ? B->GetUnrealWorldTransform().GetLocation() : (Held.IsValid() ? Held->GetActorLocation() : FVector::ZeroVector);
}

AActor* UKfGrabComponent::FindTarget(FVector* OutPoint) const
{
	// the first thing on the crosshair ray; it is grabbed only if it is a loose piece or offers a body
	UKfSliceSubsystem* Sub = UKfSliceSubsystem::Get(this);
	if (!Sub || !GetOwner()) return nullptr;
	const FKfGrabTuning& T = GetTuning();
	const KfView::FView V = KfView::Get(GetOwner());
	const FVector O = V.Location, D = V.Forward();
	double Best = (GetOwner()->GetActorLocation() - O).Size() + T.Range;
	FHitResult Hit;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(KfGrab), false, GetOwner());
	if (GetWorld()->LineTraceSingleByObjectType(Hit, O, O + D * Best, FCollisionObjectQueryParams(T.WorldObjectType.GetValue()), Q)) Best = Hit.Distance;
	double Dist;
	AActor* A = Sub->RayFirst(O, D, Best, Dist, GetOwner());
	if (!A) return nullptr;
	const FVector Point = O + D * Dist;
	FName Bone;
	if (!BodyOf(A, Point, Bone)) return nullptr;
	if (OutPoint) *OutPoint = Point;
	return A;
}

FVector UKfGrabComponent::AimPoint(const AActor* Ignore) const
{
	const KfView::FView V = KfView::Get(GetOwner());
	const FVector O = V.Location, D = V.Forward();
	double Best = 6000.0;
	FHitResult Hit;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(KfAim), false, GetOwner());
	if (Ignore) Q.AddIgnoredActor(Ignore);
	if (GetWorld()->LineTraceSingleByObjectType(Hit, O, O + D * Best, FCollisionObjectQueryParams(GetTuning().WorldObjectType.GetValue()), Q)) Best = Hit.Distance;
	if (UKfSliceSubsystem* Sub = UKfSliceSubsystem::Get(this))
		for (const TWeakObjectPtr<AActor>& W : Sub->GetSliceables())
		{
			AActor* A = W.Get();
			IKfSliceable* S = Sub->AsSliceable(A);
			double T;
			if (S && A != Ignore && A != GetOwner() && S->KfRayHit(O, D, Best, T)) Best = T;
		}
	// never aim at something between the camera and the owner
	Best = FMath::Max(Best, (GetOwner()->GetActorLocation() - O).Size() + 80.0);
	return O + D * Best;
}

bool UKfGrabComponent::Grab()
{
	FVector Point = FVector::ZeroVector;
	AActor* A = FindTarget(&Point);
	return A && GrabActor(A, Point);
}

bool UKfGrabComponent::GrabPiece(AKfDebris* D)
{
	return D && GrabActor(D, D->GetActorLocation());
}

bool UKfGrabComponent::GrabActor(AActor* A, FVector Point)
{
	if (!A || Held.IsValid()) return false;
	FName Bone;
	UPrimitiveComponent* M = BodyOf(A, Point, Bone);
	if (!M) return false;
	Held = A;
	HeldComp = M;
	HeldBone = Bone;
	HoldBias = FVector::ZeroVector;
	AKfDebris* D = Cast<AKfDebris>(A);
	if (D) { bHeldKeepAlive = D->bKeepAlive; D->bKeepAlive = true; }
	if (!M->IsSimulatingPhysics(Bone)) M->SetSimulatePhysics(true); // a pinned prop comes loose
	// a solid piece would shove its holder (or stop them walking forward): it passes through them until let go and clear
	if (M->GetCollisionResponseToChannel(ECC_Pawn) != ECR_Ignore && !IsPassingThrough(M))
	{
		Passers.Add({ M, M->GetCollisionResponseToChannel(ECC_Pawn) });
		M->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	}
	if (FBodyInstance* B = M->GetBodyInstance(Bone)) B->SetEnableGravity(false); // a ragdoll: only the limb held floats
	M->WakeAllRigidBodies();
	if (UNiagaraSystem* Sys = GetTuning().HeldTrail)
	{
		const FBox B = D ? D->KfBounds() : FBox(ForceInit);
		HeldFx = UNiagaraFunctionLibrary::SpawnSystemAttached(Sys, M, Bone, B.IsValid ? B.GetCenter() : GetHeldLocation(), FRotator::ZeroRotator,
			GetTuning().HeldTrailScale, EAttachLocation::KeepWorldPosition, false, ENCPoolMethod::None);
	}
	StreamTimer = 0;
	OnGrabbed.Broadcast(A, false);
	return true;
}

void UKfGrabComponent::Release(bool bThrow)
{
	AActor* A = Held.Get();
	UPrimitiveComponent* M = HeldComp.Get();
	const FName Bone = HeldBone;
	Held = nullptr;
	HeldComp = nullptr;
	UNiagaraComponent* Trail = HeldFx.Get();
	HeldFx = nullptr;
	FBodyInstance* B = M ? M->GetBodyInstance(Bone) : nullptr;
	if (!A || !B) { FadeOut(Trail); return; }
	const FKfGrabTuning& T = GetTuning();
	if (AKfDebris* D = Cast<AKfDebris>(A)) { D->bKeepAlive = bHeldKeepAlive; D->Age = 0; }
	B->SetEnableGravity(true);
	if (!bThrow)
	{
		FadeOut(Trail);
		B->SetLinearVelocity(B->GetUnrealWorldVelocity().GetClampedToMaxSize(T.DropSpeed), false); // just let it fall
		OnReleased.Broadcast(A, false);
		return;
	}
	// thrown at what the crosshair is on, lifted just enough that gravity brings it down there
	const FVector From = B->GetUnrealWorldTransform().GetLocation();
	const FVector To = AimPoint(A);
	const FVector Flat = To - From;
	const double Tof = Flat.Size() / FMath::Max(1.0, (double)T.ThrowSpeed);
	FVector V = Flat.GetSafeNormal() * T.ThrowSpeed;
	V.Z -= 0.5 * GetWorld()->GetGravityZ() * Tof; // GravityZ is negative
	SetAllVelocity(M, V);
	const float S = T.ThrowSpin;
	B->SetAngularVelocityInRadians(FMath::DegreesToRadians(FVector(FMath::FRandRange(-S, S), FMath::FRandRange(-S, S), FMath::FRandRange(-S, S))), false);
	FThrown Th;
	Th.Piece = A; Th.Comp = M; Th.Bone = Bone; Th.Fx = Trail; // its trail follows it through the air
	Thrown.Add(MoveTemp(Th));
	OnReleased.Broadcast(A, true);
}

void UKfGrabComponent::TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(Dt, TickType, ThisTickFunction);
	const FKfGrabTuning& T = GetTuning();
	Target = Held.IsValid() ? nullptr : FindTarget(nullptr);

	if (bHandleInput)
		if (APlayerController* PC = KfView::LocalPlayer(GetOwner()))
		{
			if (Keys.Grab.IsValid() && PC->WasInputKeyJustPressed(Keys.Grab)) Grab();
			if (Held.IsValid() && Keys.Throw.IsValid() && PC->WasInputKeyJustPressed(Keys.Throw)) Release(true);
			else if (Held.IsValid() && Keys.Grab.IsValid() && !PC->IsInputKeyDown(Keys.Grab)) Release(false);
		}

	UPrimitiveComponent* HeldM = HeldComp.Get();
	FBodyInstance* HeldB = HeldM && Held.IsValid() ? HeldM->GetBodyInstance(HeldBone) : nullptr;
	if (Held.IsValid() && !HeldB) Release(false);   // the body went (a ragdoll cut apart, or baked)
	else if (HeldB)
	{
		if (AKfDebris* D = Cast<AKfDebris>(Held.Get())) D->Age = 0;
		// float in front of the owner, along the view: pulled by a stiff, damped spring on its velocity
		const KfView::FView V = KfView::Get(GetOwner());
		const FRotationMatrix R(V.Rotation);
		const FVector Hold = GetOwner()->GetActorLocation() + FVector(0, 0, T.HoldOffset.Z)
			+ R.GetUnitAxis(EAxis::X) * T.HoldOffset.X + R.GetUnitAxis(EAxis::Y) * T.HoldOffset.Y;
		const FVector Pos = HeldB->GetUnrealWorldTransform().GetLocation();
		USkeletalMeshComponent* Sk = Cast<USkeletalMeshComponent>(HeldM);
		// a ragdoll sags under the weight hanging from the limb held: the pull grows while it stays off the
		// hold point (an integral term), until the sag is gone
		if (Sk) HoldBias = (HoldBias + (Hold - Pos) * (Dt * 3.0)).GetClampedToMaxSize(200.0);
		const FVector Want = ((Hold - Pos + HoldBias) * T.Stiffness).GetClampedToMaxSize(T.MaxPullSpeed);
		const double K = FMath::Min(1.0, (double)Dt * T.Response);
		// a ragdoll's limb follows the spring firmly, or the weight of the body hanging from it drags it down
		HeldB->SetLinearVelocity(Sk ? Want : FMath::Lerp(HeldB->GetUnrealWorldVelocity(), Want, K), false);
		HeldB->SetAngularVelocityInRadians(HeldB->GetUnrealWorldAngularVelocityInRadians() * FMath::Exp(-T.SpinDamping * Dt), false);
		// a ragdoll: the rest of the body is drawn along more loosely, so it hangs and swings from the limb held
		if (Sk)
			for (FBodyInstance* O : Sk->Bodies)
				if (O && O != HeldB && O->IsValidBodyInstance() && O->IsInstanceSimulatingPhysics())
					O->SetLinearVelocity(FMath::Lerp(O->GetUnrealWorldVelocity(), Want, K * 0.3), false);
		if (FVector::Dist(Pos, Hold) > T.Range + T.SnagDistance) Release(false); // snagged somewhere
	}

	UpdateEffects(Dt);
	UpdatePassers();

	// thrown pieces report what they strike while they are fast
	if (Thrown.Num() == 0 || T.ImpactObjectTypes.Num() == 0) return;
	FCollisionObjectQueryParams Types;
	for (const TEnumAsByte<ECollisionChannel>& C : T.ImpactObjectTypes) Types.AddObjectTypesToQuery(C.GetValue());
	for (int32 i = Thrown.Num() - 1; i >= 0; --i)
	{
		FThrown& Th = Thrown[i];
		Th.T += Dt;
		AActor* D = Th.Piece.Get();
		UPrimitiveComponent* M = Th.Comp.Get();
		FBodyInstance* Body = M ? M->GetBodyInstance(Th.Bone) : nullptr;
		if (!D || !Body || Th.T > T.ImpactWindow || D == Held.Get()) { FadeOut(Th.Fx.Get()); Thrown.RemoveAtSwap(i); continue; }
		const FVector Vel = Body->GetUnrealWorldVelocity();
		if (Vel.Size() < T.ImpactMinSpeed) continue;
		const AKfDebris* Piece = Cast<AKfDebris>(D);
		const FBox B = Piece ? Piece->KfBounds() : M->Bounds.GetBox();
		const double Rad = B.IsValid ? B.GetExtent().Size() * 0.7 : 30.0;
		const FVector P = B.IsValid ? B.GetCenter() : D->GetActorLocation();
		TArray<FOverlapResult> Hits;
		FCollisionQueryParams Q(SCENE_QUERY_STAT(KfThrown), false, GetOwner());
		Q.AddIgnoredActor(D);
		if (!GetWorld()->OverlapMultiByObjectType(Hits, P, FQuat::Identity, Types, FCollisionShape::MakeSphere((float)Rad + 20.f), Q)) continue;
		AActor* HitActor = nullptr;
		for (const FOverlapResult& H : Hits)
			if (AActor* A = H.GetActor(); A && A != GetOwner() && !Th.Struck.Contains(A)) { HitActor = A; break; }
		if (!HitActor) continue;
		Th.Struck.Add(HitActor);
		OnThrownImpact.Broadcast(D, HitActor, Vel);
		SetAllVelocity(M, Vel * T.ImpactSpeedKept); // it spends itself on the hit
		FadeOut(Th.Fx.Get());
		Thrown.RemoveAtSwap(i);
	}
}

void UKfGrabComponent::UpdatePassers()
{
	// solid again once let go and clear of the holder (bounds apart, with a margin)
	const UPrimitiveComponent* Me = GetOwner() ? Cast<UPrimitiveComponent>(GetOwner()->GetRootComponent()) : nullptr;
	for (int32 i = Passers.Num() - 1; i >= 0; --i)
	{
		UPrimitiveComponent* C = Passers[i].Comp.Get();
		if (!C) { Passers.RemoveAtSwap(i); continue; }
		if (C == HeldComp.Get()) continue;
		if (Me && C->Bounds.GetBox().Intersect(Me->Bounds.GetBox().ExpandBy(15.0))) continue;
		C->SetCollisionResponseToChannel(ECC_Pawn, Passers[i].Was);
		Passers.RemoveAtSwap(i);
	}
}

// ------------------------------------------------------------------- effects
void UKfGrabComponent::FadeOut(UNiagaraComponent* C)
{
	if (!C) return;
	C->SetAutoDestroy(true);  // the trail already drawn fades on its own, then the component goes
	C->Deactivate();
}

FVector UKfGrabComponent::GetStreamTarget() const
{
	if (StreamTarget) return StreamTarget();
	const KfView::FView V = KfView::Get(GetOwner());
	return GetOwner()->GetActorLocation() + FVector(0, 0, 40) + V.Forward() * 40.0;
}

void UKfGrabComponent::UpdateEffects(float Dt)
{
	const FKfGrabTuning& T = GetTuning();
	AActor* D = Held.Get();
	// a steady stream of trails from the piece to the owner, each on a spiralling path that swings out
	// in the middle and closes at both ends: the pull looks like a wavy current pouring into the hand
	const AKfDebris* Piece = Cast<AKfDebris>(D);
	const FBox Box = Piece ? Piece->KfBounds() : FBox(ForceInit);
	const FVector From = D ? (Box.IsValid ? Box.GetCenter() : GetHeldLocation()) : FVector::ZeroVector;
	const FVector To = D ? GetStreamTarget() : FVector::ZeroVector;
	const FVector Axis = (To - From).GetSafeNormal();
	FVector A, B;
	Axis.FindBestAxisVectors(A, B);
	auto PathAt = [&](const FStream& S)
	{
		const double U = FMath::Clamp((double)S.T, 0.0, 1.0);
		const double Th = S.Phase + S.Sign * U * T.StreamTurns * 2.0 * PI;
		return FMath::Lerp(From, To, U) + (A * FMath::Cos(Th) + B * FMath::Sin(Th)) * (T.StreamAmplitude * FMath::Sin(U * PI));
	};
	if (D && T.PullStream)
	{
		StreamTimer -= Dt;
		while (StreamTimer <= 0.f)
		{
			FStream S;
			S.Phase = FMath::FRandRange(0.f, 2.f * PI);
			S.Sign = FMath::RandBool() ? 1.f : -1.f;
			S.C = UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, T.PullStream, PathAt(S), Axis.Rotation(), T.StreamScale, false, true, ENCPoolMethod::None);
			Streams.Add(S);
			StreamTimer += T.StreamInterval;
		}
	}
	for (int32 i = Streams.Num() - 1; i >= 0; --i)
	{
		FStream& S = Streams[i];
		S.T += Dt / FMath::Max(0.05f, T.StreamTravelTime);
		UNiagaraComponent* C = S.C.Get();
		if (!C || !D || S.T >= 1.f) { FadeOut(C); Streams.RemoveAtSwap(i); continue; }
		C->SetWorldLocationAndRotation(PathAt(S), Axis.Rotation());
	}
}

void UKfGrabComponent::DrawReticle(UCanvas* Canvas) const
{
	if (!Canvas) return;
	const FKfGrabTuning& T = GetTuning();
	const float Cx = Canvas->ClipX * 0.5f, Cy = Canvas->ClipY * 0.5f;
	// plain ring and dot; it lights up when the thing under it can be grabbed (or is held)
	const bool bLit = Target.IsValid() || Held.IsValid();
	const FLinearColor C = bLit ? T.ReticleLitColor : T.ReticleColor;
	const float R = Held.IsValid() ? 10.f : 14.f;
	for (int32 i = 0; i < 16; ++i)
	{
		const float A0 = i * PI / 8.f, A1 = (i + 1) * PI / 8.f;
		FCanvasLineItem L(FVector2D(Cx + R * FMath::Cos(A0), Cy + R * FMath::Sin(A0)), FVector2D(Cx + R * FMath::Cos(A1), Cy + R * FMath::Sin(A1)));
		L.SetColor(C);
		L.LineThickness = bLit ? 2.f : 1.5f;
		Canvas->DrawItem(L);
	}
	FCanvasTileItem Dot(FVector2D(Cx - 1.5f, Cy - 1.5f), FVector2D(3.f, 3.f), C);
	Canvas->DrawItem(Dot);
}

void UKfGrabComponent::PostRenderHUD(AHUD* HUD, UCanvas* Canvas)
{
	// only on the HUD of the player who owns this tool, and only while the tool is in use
	if (!bDrawReticle || !IsActive() || (bReticleOnlyWhileHolding && !Held.IsValid()) || !HUD || HUD->GetOwningPlayerController() != KfView::LocalPlayer(GetOwner())) return;
	DrawReticle(KfView::HudCanvas(HUD, Canvas));
}
