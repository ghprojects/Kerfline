// Kerf Slicer - assault rifle.
#include "KfRifleComponent.h"
#include "KfSliceSubsystem.h"
#include "KfView.h"
#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/DamageEvents.h"
#include "Engine/World.h"
#include "GameFramework/DamageType.h"
#include "GameFramework/HUD.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"

UKfRifleComponent::UKfRifleComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	bAutoActivate = true;
	DisplayName = NSLOCTEXT("KerfSlicer", "AssaultRifle", "Assault Rifle");
	bUsesAmmo = true;
	MagazineSize = 30;
	MaxReserve = 210;
	ReloadTime = 2.0f;
}

void UKfRifleComponent::BeginPlay()
{
	Super::BeginPlay();
	bFullAuto = GetTuning().bFullAuto;
	HudHandle = AHUD::OnHUDPostRender.AddUObject(this, &UKfRifleComponent::PostRenderHUD);
}

void UKfRifleComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	AHUD::OnHUDPostRender.Remove(HudHandle);
	Super::EndPlay(Reason);
}

void UKfRifleComponent::Deactivate()
{
	bTrigger = false;
	Super::Deactivate();
}

float UKfRifleComponent::GetSpread() const
{
	const FKfRifleTuning& T = GetTuning();
	return (IsAiming() ? T.AimedSpread : T.HipSpread) + Bloom;
}

// ------------------------------------------------------------------- trigger
void UKfRifleComponent::StartFiring()
{
	if (!HasAmmoForShot()) { if (!IsReloading()) ConsumeAmmo(); return; } // dry: a click, then a reload
	bTrigger = true;
}

void UKfRifleComponent::StopFiring() { bTrigger = false; }

void UKfRifleComponent::OnFirePressed_Implementation() { StartFiring(); }
void UKfRifleComponent::OnFireReleased_Implementation() { StopFiring(); }
void UKfRifleComponent::OnAimChanged_Implementation(bool bAim) { SetAiming(bAim); }
void UKfRifleComponent::OnAltMode_Implementation() { ToggleFireMode(); }
void UKfRifleComponent::OnUnequipped_Implementation() { StopFiring(); SetAiming(false); Super::OnUnequipped_Implementation(); }

void UKfRifleComponent::HandleInput()
{
	APlayerController* PC = KfView::LocalPlayer(GetOwner());
	if (!PC) return;
	if (Keys.Aim.IsValid()) bAiming = PC->IsInputKeyDown(Keys.Aim);
	if (Keys.Reload.IsValid() && PC->WasInputKeyJustPressed(Keys.Reload)) StartReload();
	if (Keys.FireMode.IsValid() && PC->WasInputKeyJustPressed(Keys.FireMode)) ToggleFireMode();
	if (Keys.Fire.IsValid() && PC->WasInputKeyJustPressed(Keys.Fire)) StartFiring();
	if (Keys.Fire.IsValid() && PC->WasInputKeyJustReleased(Keys.Fire)) StopFiring();
}

void UKfRifleComponent::TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(Dt, TickType, ThisTickFunction);
	const FKfRifleTuning& T = GetTuning();
	if (bHandleInput && !bManaged) HandleInput();
	Bloom = FMath::Max(0.f, Bloom - T.SpreadRecovery * Dt);
	ShotTimer = FMath::Max(-Dt, ShotTimer - Dt); // never banks more than a frame of shots
	if (IsReloading()) bTrigger = false;
	const float Interval = 60.f / FMath::Max(1.f, T.FireRate);
	for (int32 Shots = 0; bTrigger && ShotTimer <= 0.f && Shots < 4; ++Shots)
	{
		if (!ConsumeAmmo()) { bTrigger = false; break; }
		FireShot();
		ShotTimer += Interval;
		if (!bFullAuto) bTrigger = false;   // single shots: one per press
	}
}

// ------------------------------------------------------------------- one bullet
AActor* UKfRifleComponent::FireShot()
{
	UWorld* World = GetWorld();
	AActor* Owner = GetOwner();
	if (!World || !Owner) return nullptr;
	const FKfRifleTuning& T = GetTuning();
	if (PreFire) PreFire();
	const KfView::FView V = KfView::Get(Owner);
	const FVector Fwd = V.Forward();
	const FVector Dir = FMath::VRandCone(Fwd, FMath::DegreesToRadians(GetSpread()));
	const FVector Muzzle = GetMuzzleLocation();
	// from the camera through the crosshair, starting level with the muzzle (nothing behind the gun is hit)
	const double MinT = FMath::Max(0.0, FVector::DotProduct(Muzzle - V.Location, Fwd));
	const FVector Start = V.Location + Dir * MinT;
	const FVector End = Start + Dir * FMath::Max(0.0, T.Range - MinT);

	// the world, skipping sliceables (those are hit on their exact surface below)
	UKfSliceSubsystem* Sub = UKfSliceSubsystem::Get(this);
	FCollisionObjectQueryParams Types;
	for (const TEnumAsByte<ECollisionChannel>& C : T.HitObjectTypes) Types.AddObjectTypesToQuery(C.GetValue());
	FCollisionQueryParams Q(SCENE_QUERY_STAT(KfRifle), true, Owner);
	FHitResult Hit;
	bool bHit = false;
	for (int32 Try = 0; Try < 6; ++Try)
	{
		if (!World->LineTraceSingleByObjectType(Hit, Start, End, Types, Q)) { bHit = false; break; }
		bHit = true;
		AActor* A = Hit.GetActor();
		if (!A || !Sub || !Sub->AsSliceable(A)) break;
		Q.AddIgnoredActor(A);
		bHit = false;
	}
	double Best = bHit ? Hit.Distance : FVector::Dist(Start, End);
	double Td = 0;
	if (AActor* S = Sub ? Sub->RayFirst(Start, Dir, Best, Td, Owner) : nullptr)
	{
		Best = Td;
		bHit = true;
		Hit = FHitResult(S, Cast<UPrimitiveComponent>(S->GetRootComponent()), Start + Dir * Td, -Dir);
		Hit.TraceStart = Start;
		Hit.TraceEnd = End;
		Hit.Distance = (float)Td;
		Hit.bBlockingHit = true;
	}
	const FVector Impact = bHit ? FVector(Hit.ImpactPoint) : End;
	AActor* HitActor = bHit ? Hit.GetActor() : nullptr;

	if (HitActor)
	{
		APawn* Pawn = Cast<APawn>(Owner);
		UGameplayStatics::ApplyPointDamage(HitActor, T.Damage, Dir, Hit, Pawn ? Pawn->GetController() : nullptr, Owner,
			T.DamageType ? T.DamageType : TSubclassOf<UDamageType>(UDamageType::StaticClass()));
		UPrimitiveComponent* P = Hit.GetComponent();
		if (P && P->IsSimulatingPhysics(Hit.BoneName) && T.Impulse > 0) P->AddImpulseAtLocation(Dir * T.Impulse, Impact, Hit.BoneName); // a ragdoll: the bone that was hit
	}

	// effects
	const FQuat ShotQ = (Impact - Muzzle).GetSafeNormal().ToOrientationQuat();
	if (T.MuzzleFlash)
	{
		const FQuat Q2 = ShotQ * T.MuzzleFlashRotation.Quaternion();
		if (USceneComponent* Attach = MuzzleComponent ? MuzzleComponent.Get() : Owner->GetRootComponent())
			UNiagaraFunctionLibrary::SpawnSystemAttached(T.MuzzleFlash, Attach, MuzzleComponent ? MuzzleSocket : NAME_None, Muzzle, Q2.Rotator(),
				T.MuzzleFlashScale, EAttachLocation::KeepWorldPosition, true, ENCPoolMethod::AutoRelease);
	}
	if (T.ShellEject)
	{
		const FMatrix M = FRotationMatrix::Make(ShotQ);
		const FVector P = Muzzle - M.GetUnitAxis(EAxis::X) * T.ShellEjectOffset.X + M.GetUnitAxis(EAxis::Y) * T.ShellEjectOffset.Y + M.GetUnitAxis(EAxis::Z) * T.ShellEjectOffset.Z;
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, T.ShellEject, P, M.GetUnitAxis(EAxis::Y).Rotation(), FVector(1.f), true, true, ENCPoolMethod::AutoRelease);
	}
	if (bHit && T.ImpactEffect)
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, T.ImpactEffect, Impact, FVector(Hit.ImpactNormal).Rotation(), T.ImpactEffectScale, true, true, ENCPoolMethod::AutoRelease);
	if (bHit && T.ImpactSound) UGameplayStatics::PlaySoundAtLocation(this, T.ImpactSound, Impact);
	if (T.FireSound) UGameplayStatics::PlaySoundAtLocation(this, T.FireSound, Muzzle);
	++ShotsFired;
	if (T.TracerEvery > 0 && ShotsFired % T.TracerEvery == 0)
	{
		// a thin ribbon turned to face the camera
		const FVector Along = (Impact - Muzzle).GetSafeNormal();
		FVector Side = FVector::CrossProduct(Along, (Muzzle - V.Location).GetSafeNormal());
		if (!Side.Normalize()) Side = FRotationMatrix(V.Rotation).GetUnitAxis(EAxis::Z);
		const double W = T.Tracer.MuzzleWidth * 0.5;
		AKfBeamFx::SpawnQuad(World, Muzzle - Side * W, Muzzle + Side * W, Impact + Side * W, Impact - Side * W, T.Tracer);
	}

	// kick and bloom
	Bloom = FMath::Min(T.MaxExtraSpread, Bloom + T.SpreadPerShot);
	if (APlayerController* PC = KfView::LocalPlayer(Owner))
	{
		const float K = IsAiming() ? T.AimedRecoilScale : 1.f;
		FRotator R = PC->GetControlRotation();
		R.Pitch = FRotator::NormalizeAxis(R.Pitch + T.RecoilPitch * K);
		R.Yaw += FMath::FRandRange(-T.RecoilYaw, T.RecoilYaw) * K;
		PC->SetControlRotation(R);
	}
	OnShot.Broadcast(HitActor, Impact, Dir);
	return HitActor;
}

// ------------------------------------------------------------------- crosshair
void UKfRifleComponent::DrawReticle(UCanvas* Canvas) const
{
	if (!Canvas) return;
	const FKfRifleTuning& T = GetTuning();
	const float Cx = Canvas->ClipX * 0.5f, Cy = Canvas->ClipY * 0.5f;
	// the gap shows the spread cone on screen
	const KfView::FView V = KfView::Get(GetOwner());
	const double TanFov = FMath::Tan(FMath::DegreesToRadians(FMath::Max(V.Fov, 1.f) * 0.5));
	const float Gap = FMath::Clamp(float(FMath::Tan(FMath::DegreesToRadians(GetSpread())) / TanFov * Cx), 4.f, 120.f);
	const FLinearColor C = IsReloading() ? T.ReticleColor * FLinearColor(1, 1, 1, 0.35f) : T.ReticleColor;
	auto Line = [&](float X0, float Y0, float X1, float Y1)
	{
		FCanvasLineItem It(FVector2D(X0, Y0), FVector2D(X1, Y1));
		It.SetColor(C);
		It.LineThickness = 2.f;
		Canvas->DrawItem(It);
	};
	const float L = 9.f;
	Line(Cx - Gap - L, Cy, Cx - Gap, Cy);
	Line(Cx + Gap, Cy, Cx + Gap + L, Cy);
	Line(Cx, Cy - Gap - L, Cx, Cy - Gap);
	Line(Cx, Cy + Gap, Cx, Cy + Gap + L);
	FCanvasTileItem Dot(FVector2D(Cx - 1.f, Cy - 1.f), FVector2D(2.f, 2.f), C);
	Canvas->DrawItem(Dot);
}

void UKfRifleComponent::PostRenderHUD(AHUD* HUD, UCanvas* Canvas)
{
	if (!bDrawReticle || bSuppressReticle || !IsActive() || !HUD || HUD->GetOwningPlayerController() != KfView::LocalPlayer(GetOwner())) return;
	UCanvas* C = KfView::HudCanvas(HUD, Canvas);
	DrawReticle(C);
	DrawAmmo(C, GetTuning().ReticleColor);
}

// ------------------------------------------------------------------- weapon wheel
void UKfRifleComponent::DrawWheelGlyph(UCanvas* Canvas, const FVector2D& Center, float Size, const FLinearColor& Color) const
{
	// a side view: stock, receiver, barrel, magazine, grip and sight
	const FVector2D Stock[] = { {-1.0, -0.12}, {-0.56, -0.16}, {-0.56, 0.12}, {-1.0, 0.26} };
	const FVector2D Recv[] = { {-0.56, -0.2}, {0.3, -0.2}, {0.3, 0.08}, {-0.56, 0.08} };
	const FVector2D Barrel[] = { {0.3, -0.13}, {1.0, -0.13}, {1.0, -0.04}, {0.3, -0.04} };
	const FVector2D Mag[] = { {-0.12, 0.08}, {-0.02, 0.58}, {0.14, 0.54}, {0.08, 0.08} };
	const FVector2D Grip[] = { {-0.4, 0.08}, {-0.5, 0.44}, {-0.34, 0.44}, {-0.26, 0.08} };
	const FVector2D Sight[] = { {-0.24, -0.2}, {-0.18, -0.34}, {0.06, -0.34}, {0.12, -0.2} };
	DrawGlyphLines(Canvas, Center, Size, Stock, Color);
	DrawGlyphLines(Canvas, Center, Size, Recv, Color, true);
	DrawGlyphLines(Canvas, Center, Size, Barrel, Color);
	DrawGlyphLines(Canvas, Center, Size, Mag, Color);
	DrawGlyphLines(Canvas, Center, Size, Grip, Color);
	DrawGlyphLines(Canvas, Center, Size, Sight, Color);
}
