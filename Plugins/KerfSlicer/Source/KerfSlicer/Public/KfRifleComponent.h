// Kerf Slicer - an assault rifle: hitscan bullets, full auto or single shots, spread, recoil, a magazine.
//
// Add it to a pawn and it is a working gun: hold left mouse to fire (600 rounds a minute by default),
// right mouse to aim (tighter spread, softer kick), R to reload, middle mouse to switch between full
// auto and single shots. Each bullet traces from the camera through the crosshair (within the spread)
// and deals Unreal point damage (Apply Point Damage) to what it hits, so any actor that handles damage
// works with it; loose physics bodies are pushed. Cut pieces and other sliceables are hit on their
// exact surface, not on a collision box.
//
// Effects are optional assets: a Niagara muzzle flash (spawned at the muzzle every shot, facing along
// the shot), shell ejection, an impact effect, sounds, and a built-in tracer streak.
// Give it the same Slot as a Kf Cutter to make one gun with two modes.
#pragma once

#include "CoreMinimal.h"
#include "KfWeaponComponent.h"
#include "Engine/DataAsset.h"
#include "InputCoreTypes.h"
#include "KfFx.h"
#include "KfRifleComponent.generated.h"

class UNiagaraSystem;
class UDamageType;
class UCanvas;

USTRUCT(BlueprintType)
struct KERFSLICER_API FKfRifleTuning
{
	GENERATED_BODY()

	// ---- firing
	/** Rounds per minute. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firing", meta = (ClampMin = "1")) float FireRate = 600.f;
	/** Starts in full auto (hold to keep firing); the alt-mode key switches to single shots and back. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firing") bool bFullAuto = true;
	/** Damage per bullet (Apply Point Damage). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firing", meta = (ClampMin = "0")) float Damage = 9.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firing") TSubclassOf<UDamageType> DamageType;
	/** How far bullets reach, cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firing", meta = (ClampMin = "0")) float Range = 12000.f;
	/** Push given to a simulating body that is hit (kg cm/s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firing", meta = (ClampMin = "0")) float Impulse = 4000.f;
	/** Object types bullets hit (besides sliceables, which are always hit on their surface). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firing") TArray<TEnumAsByte<ECollisionChannel>> HitObjectTypes = { ECC_WorldStatic, ECC_WorldDynamic, ECC_PhysicsBody, ECC_Pawn, ECC_Destructible };

	// ---- spread and recoil
	/** Cone half-angle from the hip, degrees. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spread", meta = (ClampMin = "0")) float HipSpread = 1.6f;
	/** The same while aiming. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spread", meta = (ClampMin = "0")) float AimedSpread = 0.35f;
	/** Each shot widens the cone by this much (degrees)... */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spread", meta = (ClampMin = "0")) float SpreadPerShot = 0.3f;
	/** ...up to this much extra... */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spread", meta = (ClampMin = "0")) float MaxExtraSpread = 3.f;
	/** ...and it settles back at this many degrees per second. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spread", meta = (ClampMin = "0")) float SpreadRecovery = 6.f;
	/** The view kicks up this much per shot, degrees. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spread", meta = (ClampMin = "0")) float RecoilPitch = 0.45f;
	/** Random sideways kick per shot, degrees (either way). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spread", meta = (ClampMin = "0")) float RecoilYaw = 0.2f;
	/** Kick while aiming, as a fraction. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spread", meta = (ClampMin = "0", ClampMax = "1")) float AimedRecoilScale = 0.6f;

	// ---- look and sound
	/** Niagara system spawned at the muzzle on every shot; its +X axis points along the shot. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look") TObjectPtr<UNiagaraSystem> MuzzleFlash;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look") FVector MuzzleFlashScale = FVector(1.f);
	/** Extra turn of the muzzle flash, if the system does not fire along +X. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look") FRotator MuzzleFlashRotation = FRotator::ZeroRotator;
	/** Niagara system for the spent case, spawned beside the gun. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look") TObjectPtr<UNiagaraSystem> ShellEject;
	/** Where cases come out, from the muzzle: back along the shot, right, up (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look") FVector ShellEjectOffset = FVector(45.f, 4.f, 3.f);
	/** Niagara system where a bullet lands, facing out of the surface. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look") TObjectPtr<UNiagaraSystem> ImpactEffect;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look") FVector ImpactEffectScale = FVector(1.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look") TObjectPtr<USoundBase> FireSound;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look") TObjectPtr<USoundBase> ImpactSound;
	/** A streak of light from the muzzle to where the bullet lands, every Tracer Every shots (0: none). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look", meta = (ClampMin = "0")) int32 TracerEvery = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look") FKfBeamStyle Tracer = MakeTracer();
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look") FLinearColor ReticleColor = FLinearColor(0.9f, 0.95f, 1.f);

	static FKfBeamStyle MakeTracer()
	{
		FKfBeamStyle S;
		S.Color = FLinearColor(1.f, 0.75f, 0.35f);
		S.Intensity = 12.f;
		S.Lifetime = 0.05f;
		S.MuzzleWidth = 1.4f;
		S.FlashLumens = 0.f;
		return S;
	}
};

USTRUCT(BlueprintType)
struct KERFSLICER_API FKfRifleInput
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input") FKey Fire = EKeys::LeftMouseButton;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input") FKey Aim = EKeys::RightMouseButton;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input") FKey Reload = EKeys::R;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input") FKey FireMode = EKeys::MiddleMouseButton;
};

/** A rifle setup shared between actors (Content Browser > Miscellaneous > Data Asset > Kf Rifle Settings). */
UCLASS(BlueprintType)
class KERFSLICER_API UKfRifleSettings : public UDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rifle", meta = (ShowOnlyInnerProperties)) FKfRifleTuning Tuning;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FKfOnRifleShot, AActor*, HitActor, FVector, HitLocation, FVector, Direction);

UCLASS(ClassGroup = (KerfSlicer), meta = (BlueprintSpawnableComponent, DisplayName = "Kf Rifle"))
class KERFSLICER_API UKfRifleComponent : public UKfWeaponComponent
{
	GENERATED_BODY()
public:
	UKfRifleComponent();

	/** The numbers. Ignored when Settings is set. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rifle") FKfRifleTuning Tuning;
	/** Optional shared tuning; overrides Tuning. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rifle") TObjectPtr<UKfRifleSettings> Settings;
	/** Draw the crosshair on the owning player's HUD while active (any HUD class). Off: draw it yourself. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look") bool bDrawReticle = true;
	/** Read the keys below from the owning player (not while a Kf Weapon Manager drives it). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rifle|Input") bool bHandleInput = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rifle|Input", meta = (EditCondition = "bHandleInput")) FKfRifleInput Keys;

	/** Every bullet: what it hit (null if nothing), where, and its direction. */
	UPROPERTY(BlueprintAssignable, Category = "Rifle") FKfOnRifleShot OnShot;

	const FKfRifleTuning& GetTuning() const { return Settings ? Settings->Tuning : Tuning; }

	/** Pull the trigger: fires at the fire rate while held (one shot in single-shot mode). */
	UFUNCTION(BlueprintCallable, Category = "Rifle") void StartFiring();
	UFUNCTION(BlueprintCallable, Category = "Rifle") void StopFiring();
	/** One bullet now (ignores the fire rate and the magazine). Returns what it hit. */
	UFUNCTION(BlueprintCallable, Category = "Rifle") AActor* FireShot();
	UFUNCTION(BlueprintCallable, Category = "Rifle") void SetAiming(bool bAim) { bAiming = bAim; }
	UFUNCTION(BlueprintPure, Category = "Rifle") bool IsAiming() const { return bAiming || bForceAim; }
	UFUNCTION(BlueprintPure, Category = "Rifle") bool IsFiring() const { return bTrigger; }
	UFUNCTION(BlueprintCallable, Category = "Rifle") void ToggleFireMode() { bFullAuto = !bFullAuto; }
	UFUNCTION(BlueprintPure, Category = "Rifle") bool IsFullAuto() const { return bFullAuto; }
	/** Current cone half-angle, degrees. */
	UFUNCTION(BlueprintPure, Category = "Rifle") float GetSpread() const;
	UFUNCTION(BlueprintPure, Category = "Rifle") int32 GetShotsFired() const { return ShotsFired; }
	UFUNCTION(BlueprintCallable, Category = "Rifle") void DrawReticle(UCanvas* Canvas) const;

	bool bForceAim = false;   // automation

	// Kf Weapon
	virtual void OnFirePressed_Implementation() override;
	virtual void OnFireReleased_Implementation() override;
	virtual void OnAimChanged_Implementation(bool bAim) override;
	virtual void OnAltMode_Implementation() override;
	virtual void OnUnequipped_Implementation() override;

	virtual void DrawWheelGlyph(UCanvas* Canvas, const FVector2D& Center, float Size, const FLinearColor& Color) const override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void Deactivate() override;

private:
	void PostRenderHUD(class AHUD* HUD, UCanvas* Canvas);
	void HandleInput();
	FDelegateHandle HudHandle;
	bool bTrigger = false;
	bool bAiming = false;
	bool bFullAuto = true;
	float ShotTimer = 0;
	float Bloom = 0;
	int32 ShotsFired = 0;
};
