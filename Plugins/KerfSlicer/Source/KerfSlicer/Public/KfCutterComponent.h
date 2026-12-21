// Kerf Slicer - the fan-beam cutter.
//
// Add it to a pawn and it is a working gun: aim (right mouse or Shift), fire (left mouse), middle mouse
// turns the cut a quarter, the wheel turns it in steps, R reloads, and holding fire while aiming spins
// the cut line until you let go. It has a magazine (10 shots by default, see Ammo). The cut is exactly the reticle line on screen: rays from the camera through every point of
// that line, each cutting only the first thing it reaches, and the cut plane holds all of those rays.
//
// Every number is in Tuning (Details panel), or share one set between actors with a Kf Cutter Settings
// data asset. It is a Kf Weapon: with a Kf Weapon Manager on the actor, the manager drives it (fire,
// aim, middle mouse flips, wheel turns the cut while aiming) and its own Keys are not read. Alone, it
// reads Keys itself; turn off Handle Input to drive it from Blueprint or C++ (Fire, Set Aiming,
// Start Spin / Release Spin, Roll Fan...). It draws its reticle on the owner's HUD.
#pragma once

#include "CoreMinimal.h"
#include "KfWeaponComponent.h"
#include "Engine/DataAsset.h"
#include "Delegates/IDelegateInstance.h"
#include "InputCoreTypes.h"
#include "KfFx.h"
#include "KfCutterComponent.generated.h"

class UCanvas;
class USoundBase;

USTRUCT(BlueprintType)
struct KERFSLICER_API FKfCutterTuning
{
	GENERATED_BODY()

	// ---- firing
	/** How far the beam cuts, cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firing", meta = (ClampMin = "0")) float Range = 2600.f;
	/** Seconds between shots. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firing", meta = (ClampMin = "0")) float Cooldown = 0.35f;
	/** Half the reticle line's length on screen (pixels) from the hip: the width of the cut. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firing", meta = (ClampMin = "1")) float ReticleHalfLength = 36.f;
	/** The same while aiming. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firing", meta = (ClampMin = "1")) float ReticleHalfLengthAimed = 56.f;
	/** Rays per side of the reticle line (more: thin things are never missed; each costs a ray test). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firing", meta = (ClampMin = "1", ClampMax = "64")) int32 RaysPerSide = 12;
	/** Walls (this object type) stop the beam: only what is visible in the reticle is cut. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firing") bool bBlockedByWorld = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firing", meta = (EditCondition = "bBlockedByWorld")) TEnumAsByte<ECollisionChannel> WorldObjectType = ECC_WorldStatic;
	/** Most targets one shot can cut. 0: no limit. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firing", meta = (ClampMin = "0")) int32 MaxTargets = 0;

	// ---- cut angle
	/** Angle the cut starts at, degrees (0 = horizontal, 90 = vertical). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cut Angle") float StartAngle = 0.f;
	/** One wheel step, degrees. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cut Angle", meta = (ClampMin = "0")) float RollStep = 15.f;
	/** The flip key turns it by this much, degrees. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cut Angle") float FlipAngle = 90.f;
	/** Holding fire while aiming spins the cut line; letting go fires at that angle. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cut Angle") bool bSpinWhileHeld = true;
	/** Top spin speed, degrees per second. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cut Angle", meta = (ClampMin = "0")) float SpinSpeedMax = 360.f;
	/** Fraction of the top speed it spins at. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cut Angle", meta = (ClampMin = "0", ClampMax = "1")) float SpinSpeed = 0.75f;
	/** Held shorter than this (seconds) is a click: it fires without spinning. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cut Angle", meta = (ClampMin = "0")) float SpinDelay = 0.18f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cut Angle") bool bSpinClockwise = true;

	// ---- look and sound
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look") FKfBeamStyle Beam;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look") TObjectPtr<USoundBase> FireSound;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look") FLinearColor ReticleColor = FLinearColor(0.3f, 1.f, 0.9f);
	/** The reticle turns this colour while the cutter cools down. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look") FLinearColor ReticleHotColor = FLinearColor(1.f, 0.7f, 0.2f);
};

USTRUCT(BlueprintType)
struct KERFSLICER_API FKfCutterInput
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input") FKey Fire = EKeys::LeftMouseButton;
	/** Any of these held: aiming. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input") TArray<FKey> Aim = { EKeys::RightMouseButton, EKeys::LeftShift, EKeys::RightShift };
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input") FKey Flip = EKeys::MiddleMouseButton;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input") FKey Reload = EKeys::R;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input") FKey RollClockwise = EKeys::MouseScrollDown;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input") FKey RollCounterClockwise = EKeys::MouseScrollUp;
};

/** A cutter setup shared between actors (Content Browser > Miscellaneous > Data Asset > Kf Cutter Settings). */
UCLASS(BlueprintType)
class KERFSLICER_API UKfCutterSettings : public UDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cutter", meta = (ShowOnlyInnerProperties)) FKfCutterTuning Tuning;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FKfOnCutterFired, int32, Targets, FVector, PlaneNormal);

UCLASS(ClassGroup = (KerfSlicer), meta = (BlueprintSpawnableComponent, DisplayName = "Kf Cutter"))
class KERFSLICER_API UKfCutterComponent : public UKfWeaponComponent
{
	GENERATED_BODY()
public:
	UKfCutterComponent();

	/** The numbers. Ignored when Settings is set. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cutter") FKfCutterTuning Tuning;
	/** Draw the reticle on the owning player's HUD while active (any HUD class). Off: draw it yourself. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look") bool bDrawReticle = true;
	/** Optional shared tuning; overrides Tuning. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cutter") TObjectPtr<UKfCutterSettings> Settings;
	/** Read the keys below from the owning player every frame (not while a Kf Weapon Manager drives it). Off: call the functions yourself. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cutter|Input") bool bHandleInput = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cutter|Input", meta = (EditCondition = "bHandleInput")) FKfCutterInput Keys;

	UPROPERTY(BlueprintAssignable, Category = "Cutter") FKfOnCutterFired OnFired;

	const FKfCutterTuning& GetTuning() const { return Settings ? Settings->Tuning : Tuning; }

	/** Fire now (ignores the cooldown and the magazine). Returns how many things it started cutting. */
	UFUNCTION(BlueprintCallable, Category = "Cutter") int32 Fire();
	/** Fire if the cooldown is over (otherwise as soon as it is), using a round from the magazine. */
	UFUNCTION(BlueprintCallable, Category = "Cutter") void TryFire();
	UFUNCTION(BlueprintCallable, Category = "Cutter") void SetAiming(bool bAim) { bAimingExternal = bAim; }
	UFUNCTION(BlueprintPure, Category = "Cutter") bool IsAiming() const { return bAiming; }
	/** Begin spinning the cut line (as if fire were held while aiming). */
	UFUNCTION(BlueprintCallable, Category = "Cutter") void StartSpin();
	/** Stop spinning and fire at the angle reached. */
	UFUNCTION(BlueprintCallable, Category = "Cutter") void ReleaseSpin();
	UFUNCTION(BlueprintPure, Category = "Cutter") bool IsSpinning() const { return bSpinHeld; }
	/** Cut angle in degrees, (-90, 90]: 0 horizontal, 90 vertical. */
	UFUNCTION(BlueprintPure, Category = "Cutter") float GetCutAngle() const { return FMath::RadiansToDegrees(FanRoll); }
	UFUNCTION(BlueprintCallable, Category = "Cutter") void SetCutAngle(float Degrees) { SetFanRoll(FMath::DegreesToRadians(Degrees)); }
	/** Turn the cut by Steps wheel steps (positive: counter-clockwise on screen). */
	UFUNCTION(BlueprintCallable, Category = "Cutter") void RollFan(int32 Steps);
	UFUNCTION(BlueprintCallable, Category = "Cutter") void Flip();
	/** 1 just after a shot, 0 when ready. */
	UFUNCTION(BlueprintPure, Category = "Cutter") float GetHeat() const;
	UFUNCTION(BlueprintPure, Category = "Cutter") float GetReticleHalfLength() const;
	UFUNCTION(BlueprintPure, Category = "Cutter") int32 GetLastTargets() const { return LastTargets; }
	/** Draw the reticle (the cut line) at the centre of a HUD canvas. */
	UFUNCTION(BlueprintCallable, Category = "Cutter") void DrawReticle(UCanvas* Canvas) const;

	// ---- C++
	float FanRoll = 0;               // radians
	bool bForceAim = false;          // keep aiming without input (automation)
	void SetFanRoll(float Radians);  // any angle; kept in (-90, 90] degrees (a line has no head or tail)
	// The reticle in the rendered view: eye, centre ray, the line's direction across it, tan of its half angle.
	void GetCutterView(FVector& OutOrigin, FVector& OutCenter, FVector& OutAxis, double& OutTanHalf) const;
	// Fire along an explicit fan; MinT skips anything nearer than that along the centre ray.
	int32 FireRays(const FVector& Origin, const FVector& Center, const FVector& Axis, double TanHalf, double MinT, const FVector& Muzzle);

	// Kf Weapon (the manager's input)
	virtual void OnFirePressed_Implementation() override;
	virtual void OnFireReleased_Implementation() override;
	virtual void OnAimChanged_Implementation(bool bAim) override;
	virtual void OnAltMode_Implementation() override;
	virtual bool OnWheelWhileAiming_Implementation(int32 Steps) override;
	virtual void OnUnequipped_Implementation() override;

	virtual void DrawWheelGlyph(UCanvas* Canvas, const FVector2D& Center, float Size, const FLinearColor& Color) const override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void Deactivate() override;

private:
	void PostRenderHUD(class AHUD* HUD, UCanvas* Canvas);
	FDelegateHandle HudHandle;
	void HandleInput(float Dt);
	bool bAiming = false;
	bool bAimingExternal = false;
	bool bSpinHeld = false;
	float SpinHeldTime = 0;
	bool bFireQueued = false;
	float Cooldown = 0;
	int32 LastTargets = 0;
};
