// Kerf Slicer - the fan-beam cutter.
#include "KfCutterComponent.h"
#include "KfProfile.h"
#include "KfSliceSubsystem.h"
#include "KfView.h"
#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "GameFramework/HUD.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"

UKfCutterComponent::UKfCutterComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	bAutoActivate = true;
	DisplayName = NSLOCTEXT("KerfSlicer", "KerfCutter", "Kerf Cutter");
	bUsesAmmo = true;
	MagazineSize = 10;
	MaxReserve = 60;
	ReloadTime = 1.6f;
}

void UKfCutterComponent::BeginPlay()
{
	Super::BeginPlay();
	SetCutAngle(GetTuning().StartAngle);
	HudHandle = AHUD::OnHUDPostRender.AddUObject(this, &UKfCutterComponent::PostRenderHUD);
}

void UKfCutterComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	AHUD::OnHUDPostRender.Remove(HudHandle);
	Super::EndPlay(Reason);
}

void UKfCutterComponent::Deactivate()
{
	bSpinHeld = false;
	bFireQueued = false;
	bAiming = false;
	Super::Deactivate();
}

float UKfCutterComponent::GetHeat() const
{
	const float C = GetTuning().Cooldown;
	return C > 0 ? FMath::Clamp(Cooldown / C, 0.f, 1.f) : 0.f;
}

float UKfCutterComponent::GetReticleHalfLength() const
{
	const FKfCutterTuning& T = GetTuning();
	return bAiming ? T.ReticleHalfLengthAimed : T.ReticleHalfLength;
}

void UKfCutterComponent::SetFanRoll(float R)
{
	// a cut line has no head or tail, so its angle lives in (-90, 90] degrees and wraps around:
	// it keeps turning forever instead of stopping at vertical
	while (R > HALF_PI + 1e-3f) R -= PI;
	while (R <= -HALF_PI + 1e-3f) R += PI;
	FanRoll = R;
}

void UKfCutterComponent::RollFan(int32 Steps) { SetFanRoll(FanRoll + Steps * FMath::DegreesToRadians(GetTuning().RollStep)); }
void UKfCutterComponent::Flip() { SetFanRoll(FanRoll + FMath::DegreesToRadians(GetTuning().FlipAngle)); }

// ---- driven by a Kf Weapon Manager
void UKfCutterComponent::OnFirePressed_Implementation()
{
	if (!HasAmmoForShot()) { if (!IsReloading()) ConsumeAmmo(); return; } // dry: a click, then a reload
	const bool bAimNow = bAiming || bAimingExternal || bForceAim;
	if (bAimNow && GetTuning().bSpinWhileHeld) StartSpin(); // aiming: hold to spin, fire on release
	else TryFire();                                        // from the hip: fire now
}
void UKfCutterComponent::OnFireReleased_Implementation() { ReleaseSpin(); }
void UKfCutterComponent::OnAimChanged_Implementation(bool bAim) { SetAiming(bAim); }
void UKfCutterComponent::OnAltMode_Implementation() { Flip(); }
bool UKfCutterComponent::OnWheelWhileAiming_Implementation(int32 Steps) { RollFan(Steps); return true; }
void UKfCutterComponent::OnUnequipped_Implementation() { SetAiming(false); Super::OnUnequipped_Implementation(); }

void UKfCutterComponent::StartSpin() { bSpinHeld = true; SpinHeldTime = 0; }
void UKfCutterComponent::ReleaseSpin() { if (bSpinHeld) { bSpinHeld = false; bFireQueued = true; } }
void UKfCutterComponent::TryFire() { bFireQueued = true; }

void UKfCutterComponent::TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(Dt, TickType, ThisTickFunction);
	Cooldown = FMath::Max(0.f, Cooldown - Dt);
	bAiming = false;
	if (bHandleInput && !bManaged) HandleInput(Dt);
	bAiming = bAiming || bAimingExternal || bForceAim || bSpinHeld;
	if (IsReloading()) { bSpinHeld = false; bFireQueued = false; } // no shots while reloading
	const FKfCutterTuning& T = GetTuning();
	if (bSpinHeld)
	{
		// held: the line spins by itself, after a moment so that a click does not turn it
		SpinHeldTime += Dt;
		const float SpinT = FMath::Min(Dt, SpinHeldTime - T.SpinDelay);
		if (SpinT > 0.f && T.bSpinWhileHeld)
			SetFanRoll(FanRoll + (T.bSpinClockwise ? -1.f : 1.f) * FMath::DegreesToRadians(T.SpinSpeedMax * T.SpinSpeed * SpinT));
	}
	if (bFireQueued && !bSpinHeld && Cooldown <= 0) { bFireQueued = false; if (ConsumeAmmo()) Fire(); }
}

void UKfCutterComponent::HandleInput(float Dt)
{
	bAiming = false;
	APlayerController* PC = KfView::LocalPlayer(GetOwner());
	if (!PC) return;
	const FKfCutterInput& K = Keys;
	for (const FKey& A : K.Aim) if (A.IsValid() && PC->IsInputKeyDown(A)) bAiming = true;
	bAiming = bAiming || bAimingExternal || bForceAim || bSpinHeld;
	if (K.Flip.IsValid() && PC->WasInputKeyJustPressed(K.Flip)) Flip();
	if (K.Reload.IsValid() && PC->WasInputKeyJustPressed(K.Reload)) StartReload();
	if (K.RollCounterClockwise.IsValid() && PC->WasInputKeyJustPressed(K.RollCounterClockwise)) RollFan(1);
	if (K.RollClockwise.IsValid() && PC->WasInputKeyJustPressed(K.RollClockwise)) RollFan(-1);
	if (!K.Fire.IsValid()) return;
	if (PC->WasInputKeyJustPressed(K.Fire) && !HasAmmoForShot()) { if (!IsReloading()) ConsumeAmmo(); return; }
	if (PC->WasInputKeyJustPressed(K.Fire))
	{
		if (bAiming && GetTuning().bSpinWhileHeld) StartSpin(); // aiming: hold to spin, fire on release
		else bFireQueued = true;                                  // from the hip: fire now
	}
	if (bSpinHeld && !PC->IsInputKeyDown(K.Fire)) ReleaseSpin();  // let go (a quick click too)
}

void UKfCutterComponent::GetCutterView(FVector& OutOrigin, FVector& OutCenter, FVector& OutAxis, double& OutTanHalf) const
{
	// The reticle is drawn at the screen centre with half length L pixels along (cos roll, -sin roll).
	// Each point of that screen line is a ray from the eye, and all of those rays lie in one plane.
	// Work in exactly the view that was rendered, so "what is under the reticle" is what gets cut.
	const KfView::FView View = KfView::Get(GetOwner());
	APlayerController* PC = View.PC;
	const FRotationMatrix M(View.Rotation);
	FVector Center = M.GetUnitAxis(EAxis::X);
	const FVector Right = M.GetUnitAxis(EAxis::Y), Up = M.GetUnitAxis(EAxis::Z);
	const float L = GetReticleHalfLength();
	const FVector2D ScreenDir(FMath::Cos(FanRoll), -FMath::Sin(FanRoll)); // screen y points down
	int32 W = 0, H = 0;
	if (PC) PC->GetViewportSize(W, H);
	FVector Edge;
	bool bProjected = false;
	if (PC && W > 0 && H > 0)
	{
		FVector L0, D0, L1, D1;
		if (PC->DeprojectScreenPositionToWorld(W * 0.5f, H * 0.5f, L0, D0) &&
			PC->DeprojectScreenPositionToWorld(W * 0.5f + ScreenDir.X * L, H * 0.5f + ScreenDir.Y * L, L1, D1))
		{
			Center = D0; Edge = D1; bProjected = true;
		}
	}
	if (!bProjected)
	{
		// no viewport (AI owner, headless run): the same projection with the horizontal field of view kept
		const double K = FMath::Tan(FMath::DegreesToRadians(View.Fov * 0.5)) / ((W > 0 ? W : 1280) * 0.5);
		Edge = (Center + Right * (ScreenDir.X * L * K) + Up * (-ScreenDir.Y * L * K)).GetSafeNormal();
	}
	const double Along = FVector::DotProduct(Edge, Center);
	FVector Axis = Edge - Center * Along;
	OutTanHalf = Axis.Size() / FMath::Max(Along, 1e-6);
	if (!Axis.Normalize()) Axis = Right * FMath::Cos(FanRoll) + Up * FMath::Sin(FanRoll);
	OutOrigin = View.Location;
	OutCenter = Center;
	OutAxis = Axis;
}

int32 UKfCutterComponent::Fire()
{
	KF_PROF(FireCutter);
	Cooldown = GetTuning().Cooldown;
	if (PreFire) PreFire();
	FVector Origin, Center, Axis;
	double TanHalf = 0;
	GetCutterView(Origin, Center, Axis, TanHalf);
	const FVector Muzzle = GetMuzzleLocation();
	// nothing between the camera and the gun can be cut (the beam leaves the gun)
	const double MinT = FMath::Max(0.0, FVector::DotProduct(Muzzle - Origin, Center));
	return FireRays(Origin, Center, Axis, TanHalf, MinT, Muzzle);
}

int32 UKfCutterComponent::FireRays(const FVector& Origin, const FVector& Center, const FVector& AxisIn, double TanHalf, double MinT, const FVector& Muzzle)
{
	UKfSliceSubsystem* Sub = UKfSliceSubsystem::Get(this);
	UWorld* World = GetWorld();
	if (!Sub || !World) return 0;
	const FKfCutterTuning& T = GetTuning();
	FVector Axis = AxisIn - Center * FVector::DotProduct(AxisIn, Center);
	if (!Axis.Normalize()) Axis = FVector::CrossProduct(Center, FVector::UpVector).GetSafeNormal();
	// every reticle ray lies in this plane, so on screen the cut runs exactly along the reticle line
	const FVector N = FVector::CrossProduct(Center, Axis).GetSafeNormal();
	const double D = FVector::DotProduct(N, Origin);

	// Sample the reticle line. Each ray cuts only the FIRST thing it reaches (walls block it), so only
	// what is visible inside the reticle is cut - nothing beside it, nothing behind it.
	const int32 Samples = FMath::Max(1, T.RaysPerSide);
	FCollisionQueryParams Q(SCENE_QUERY_STAT(KfBeam), false, GetOwner());
	const FCollisionObjectQueryParams Walls(T.WorldObjectType.GetValue());
	TArray<AActor*> ToCut;
	double CenterDist = T.Range;
	for (int32 k = -Samples; k <= Samples; ++k)
	{
		const FVector Rd = (Center + Axis * (TanHalf * k / Samples)).GetSafeNormal();
		const FVector Start = Origin + Rd * MinT;
		double Best = FMath::Max(0.0, T.Range - MinT);
		FHitResult Hit;
		if (T.bBlockedByWorld && World->LineTraceSingleByObjectType(Hit, Start, Start + Rd * Best, Walls, Q)) Best = Hit.Distance;
		double Td;
		if (AActor* First = Sub->RayFirst(Start, Rd, Best, Td, GetOwner())) { ToCut.AddUnique(First); Best = Td; }
		if (k == 0) CenterDist = MinT + Best;
	}
	int32 Targets = 0;
	for (AActor* A : ToCut)
	{
		if (T.MaxTargets > 0 && Targets >= T.MaxTargets) break;
		if (Sub->RequestSlice(A, N, D)) ++Targets;
	}

	// beam: from the muzzle out to where the two ends of the reticle land
	const FVector EndA = Origin + (Center + Axis * TanHalf).GetSafeNormal() * CenterDist;
	const FVector EndB = Origin + (Center - Axis * TanHalf).GetSafeNormal() * CenterDist;
	const double Half = T.Beam.MuzzleWidth * 0.5;
	AKfBeamFx::SpawnQuad(World, Muzzle - Axis * Half, Muzzle + Axis * Half, EndA, EndB, T.Beam);
	if (T.FireSound) UGameplayStatics::PlaySoundAtLocation(this, T.FireSound, Muzzle);
	LastTargets = Targets;
	OnFired.Broadcast(Targets, N);
	return Targets;
}

void UKfCutterComponent::DrawReticle(UCanvas* Canvas) const
{
	if (!Canvas) return;
	const FKfCutterTuning& T = GetTuning();
	const float Cx = Canvas->ClipX * 0.5f, Cy = Canvas->ClipY * 0.5f;
	const float L = GetReticleHalfLength();
	const float Cs = FMath::Cos(FanRoll), Sn = FMath::Sin(FanRoll);
	const FLinearColor C = FMath::Lerp(T.ReticleColor, T.ReticleHotColor, GetHeat());
	auto Line = [&](float X0, float Y0, float X1, float Y1)
	{
		FCanvasLineItem It(FVector2D(X0, Y0), FVector2D(X1, Y1));
		It.SetColor(C);
		It.LineThickness = 2.f;
		Canvas->DrawItem(It);
	};
	// exactly the cut: everything under this line (first surface only) is cut along it
	Line(Cx - Cs * L, Cy + Sn * L, Cx - Cs * 8, Cy + Sn * 8);
	Line(Cx + Cs * 8, Cy - Sn * 8, Cx + Cs * L, Cy - Sn * L);
	for (const float E : { -L, L }) // end ticks mark how far the cut reaches
	{
		const float Ex = Cx + Cs * E, Ey = Cy - Sn * E;
		Line(Ex - Sn * 6, Ey - Cs * 6, Ex + Sn * 6, Ey + Cs * 6);
	}
	FCanvasTileItem Dot(FVector2D(Cx - 1.5f, Cy - 1.5f), FVector2D(3.f, 3.f), C);
	Canvas->DrawItem(Dot);
}

void UKfCutterComponent::PostRenderHUD(AHUD* HUD, UCanvas* Canvas)
{
	// only on the HUD of the player who owns this tool, and only while the tool is in use
	if (!bDrawReticle || bSuppressReticle || !IsActive() || !HUD || HUD->GetOwningPlayerController() != KfView::LocalPlayer(GetOwner())) return;
	UCanvas* C = KfView::HudCanvas(HUD, Canvas);
	DrawReticle(C);
	DrawAmmo(C, GetTuning().ReticleColor);
}

// ------------------------------------------------------------------- weapon wheel
void UKfCutterComponent::DrawWheelGlyph(UCanvas* Canvas, const FVector2D& Center, float Size, const FLinearColor& Color) const
{
	// a squat industrial cutter: body, grip, the two emitter prongs and the cutting line between them
	const FVector2D Body[] = { {-0.85, -0.22}, {0.35, -0.22}, {0.35, 0.16}, {-0.85, 0.16} };
	const FVector2D Grip[] = { {-0.6, 0.16}, {-0.74, 0.62}, {-0.48, 0.62}, {-0.34, 0.16} };
	const FVector2D Top[] = { {0.35, -0.12}, {0.62, -0.42}, {0.86, -0.42} };
	const FVector2D Bot[] = { {0.35, 0.06}, {0.62, 0.36}, {0.86, 0.36} };
	const FVector2D Cut[] = { {0.98, -0.62}, {0.98, 0.56} };
	const FVector2D Tank[] = { {-0.7, -0.22}, {-0.6, -0.4}, {-0.1, -0.4}, {0.0, -0.22} };
	DrawGlyphLines(Canvas, Center, Size, Body, Color, true);
	DrawGlyphLines(Canvas, Center, Size, Grip, Color);
	DrawGlyphLines(Canvas, Center, Size, Top, Color);
	DrawGlyphLines(Canvas, Center, Size, Bot, Color);
	DrawGlyphLines(Canvas, Center, Size, Tank, Color);
	DrawGlyphLines(Canvas, Center, Size, Cut, Color);
}
