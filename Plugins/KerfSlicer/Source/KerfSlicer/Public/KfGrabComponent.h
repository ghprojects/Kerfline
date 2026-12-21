// Kerf Slicer - the kinetic grab: pull a loose piece to you, carry it, drop it or throw it at the reticle.
//
// Add it to a pawn. With Handle Input on: hold the grab key (left mouse) on a loose piece to pull it in,
// let go to drop it, press throw (right mouse) while holding to throw it where the crosshair points.
// Loose pieces (AKfDebris: cut parts, and meshes made sliceable) can be grabbed, and so can any sliceable
// actor that offers a body through IKfSliceable::KfGrabBody (a ragdoll is held by the limb under the
// crosshair, the rest of it hanging). Thrown things report what they strike through OnThrownImpact
// (deal damage there).
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/DataAsset.h"
#include "Delegates/IDelegateInstance.h"
#include "InputCoreTypes.h"
#include "KfHoldAbility.h"
#include "KfGrabComponent.generated.h"

class AKfDebris;
class UCanvas;
class UNiagaraSystem;
class UNiagaraComponent;

USTRUCT(BlueprintType)
struct KERFSLICER_API FKfGrabTuning
{
	GENERATED_BODY()
	/** How far it reaches beyond the owner, cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grab", meta = (ClampMin = "0")) float Range = 2500.f;
	/** Biggest piece it can lift, cm^3 (1.5 million is a 115 cm cube). 0: no limit. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grab", meta = (ClampMin = "0")) float MaxVolume = 1.5e6f;
	/** Where it holds the piece: forward along the view, right, up (from the owner's location), cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grab") FVector HoldOffset = FVector(190.f, -15.f, 45.f);
	/** Spring strength pulling it to the hold point (1/s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grab", meta = (ClampMin = "0")) float Stiffness = 9.f;
	/** Fastest it is pulled, cm/s. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grab", meta = (ClampMin = "0")) float MaxPullSpeed = 2400.f;
	/** How quickly its velocity follows the spring (1/s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grab", meta = (ClampMin = "0")) float Response = 12.f;
	/** How quickly its spin dies down while held (1/s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grab", meta = (ClampMin = "0")) float SpinDamping = 3.f;
	/** It is let go when it gets stuck this far (cm) beyond Range from the hold point. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grab", meta = (ClampMin = "0")) float SnagDistance = 600.f;
	/** Speed cap when dropped, cm/s. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Throw", meta = (ClampMin = "0")) float DropSpeed = 500.f;
	/** Throw speed, cm/s. It is lifted just enough that gravity brings it down on the target. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Throw", meta = (ClampMin = "0")) float ThrowSpeed = 3200.f;
	/** Random tumble when thrown, degrees per second. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Throw", meta = (ClampMin = "0")) float ThrowSpin = 200.f;
	/** A thrown piece reports hits while faster than this, cm/s... */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Throw", meta = (ClampMin = "0")) float ImpactMinSpeed = 450.f;
	/** ...for this many seconds after the throw. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Throw", meta = (ClampMin = "0")) float ImpactWindow = 2.5f;
	/** Speed the piece keeps after it strikes something (fraction). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Throw", meta = (ClampMin = "0", ClampMax = "1")) float ImpactSpeedKept = 0.35f;
	/** Object types a thrown piece can strike. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Throw") TArray<TEnumAsByte<ECollisionChannel>> ImpactObjectTypes = { ECC_Pawn };
	/** Walls of this type stop the reach. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grab") TEnumAsByte<ECollisionChannel> WorldObjectType = ECC_WorldStatic;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look") FLinearColor ReticleColor = FLinearColor(0.75f, 0.8f, 0.85f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look") FLinearColor ReticleLitColor = FLinearColor(0.3f, 1.f, 0.9f);

	// ---- the pull's look (optional Niagara ribbon-trail systems: anything that leaves a trail as it moves)
	/** Streamed from the held piece to you while you hold it: each copy travels a spiralling, wavy path and leaves its trail. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effects") TObjectPtr<UNiagaraSystem> PullStream;
	/** Seconds between copies of the stream. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effects", meta = (ClampMin = "0.02")) float StreamInterval = 0.09f;
	/** Seconds each copy takes to arrive. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effects", meta = (ClampMin = "0.05")) float StreamTravelTime = 0.35f;
	/** How far the path swings out from the straight line, cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effects", meta = (ClampMin = "0")) float StreamAmplitude = 24.f;
	/** Turns of the spiral along the way. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effects", meta = (ClampMin = "0")) float StreamTurns = 1.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effects") FVector StreamScale = FVector(1.f);
	/** Rides on the held piece (and on it in flight after a throw). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effects") TObjectPtr<UNiagaraSystem> HeldTrail;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effects") FVector HeldTrailScale = FVector(1.f);
};

USTRUCT(BlueprintType)
struct KERFSLICER_API FKfGrabInput
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input") FKey Grab = EKeys::LeftMouseButton;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input") FKey Throw = EKeys::RightMouseButton;
};

/** A grab setup shared between actors. */
UCLASS(BlueprintType)
class KERFSLICER_API UKfGrabSettings : public UDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grab", meta = (ShowOnlyInnerProperties)) FKfGrabTuning Tuning;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FKfOnThrownImpact, AActor*, Piece, AActor*, HitActor, FVector, Velocity);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FKfOnGrabEvent, AActor*, Piece, bool, bThrown);

UCLASS(ClassGroup = (KerfSlicer), meta = (BlueprintSpawnableComponent, DisplayName = "Kf Grab"))
class KERFSLICER_API UKfGrabComponent : public UActorComponent, public IKfHoldAbility
{
	GENERATED_BODY()
public:
	UKfGrabComponent();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grab") FKfGrabTuning Tuning;
	/** Draw the reticle on the owning player's HUD while active (any HUD class). Off: draw it yourself. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look") bool bDrawReticle = true;
	/** Draw the ring only while holding something (set by a Kf Weapon Manager, so it does not cover the weapon's reticle). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look") bool bReticleOnlyWhileHolding = false;
	/** Optional shared tuning; overrides Tuning. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grab") TObjectPtr<UKfGrabSettings> Settings;
	/** Read the keys below from the owning player (a Kf Weapon Manager turns this off and uses its grab key). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grab|Input") bool bHandleInput = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grab|Input", meta = (EditCondition = "bHandleInput")) FKfGrabInput Keys;

	/** A thrown piece struck an actor of one of the impact object types. */
	UPROPERTY(BlueprintAssignable, Category = "Grab") FKfOnThrownImpact OnThrownImpact;
	UPROPERTY(BlueprintAssignable, Category = "Grab") FKfOnGrabEvent OnGrabbed;
	/** Dropped (bThrown false) or thrown. */
	UPROPERTY(BlueprintAssignable, Category = "Grab") FKfOnGrabEvent OnReleased;

	const FKfGrabTuning& GetTuning() const { return Settings ? Settings->Tuning : Tuning; }

	/** Grab what is under the crosshair. False if there is nothing grabbable. */
	UFUNCTION(BlueprintCallable, Category = "Grab") bool Grab();
	/** Grab this piece (ignores range). */
	UFUNCTION(BlueprintCallable, Category = "Grab") bool GrabPiece(AKfDebris* Piece);
	/** Grab a loose piece, or the body a sliceable offers at Point (ignores range). */
	UFUNCTION(BlueprintCallable, Category = "Grab") bool GrabActor(AActor* Actor, FVector Point);
	UFUNCTION(BlueprintCallable, Category = "Grab") void Drop() { Release(false); }
	UFUNCTION(BlueprintCallable, Category = "Grab") void Throw() { Release(true); }
	UFUNCTION(BlueprintPure, Category = "Grab") bool IsHolding() const { return Held.IsValid(); }

	// IKfHoldAbility: a Kf Weapon Manager on the same actor drives it from its grab key
	virtual void HoldStart() override { Grab(); }
	virtual void HoldEnd() override { if (IsHolding()) Drop(); }
	virtual bool HoldThrow() override { if (!IsHolding()) return false; Throw(); return true; }
	virtual bool IsHoldingSomething() const override { return IsHolding(); }
	virtual void OnManagedByWeapons() override { bHandleInput = false; bReticleOnlyWhileHolding = true; Activate(true); }
	UFUNCTION(BlueprintPure, Category = "Grab") AActor* GetHeld() const { return Held.Get(); }
	/** Where the held body is (the limb held, for a ragdoll); zero when holding nothing. */
	UFUNCTION(BlueprintPure, Category = "Grab") FVector GetHeldLocation() const;
	/** The grabbable thing under the crosshair right now, or null. */
	UFUNCTION(BlueprintPure, Category = "Grab") AActor* GetTarget() const { return Target.Get(); }
	/** The grabbable thing under the crosshair (in range, light enough), or null; OutPoint: where the crosshair meets it. */
	AActor* FindTarget(FVector* OutPoint) const;
	UFUNCTION(BlueprintCallable, Category = "Grab") AActor* FindTarget() const { return FindTarget(nullptr); }
	/** Where the crosshair points (first wall or sliceable), ignoring one actor. */
	UFUNCTION(BlueprintCallable, Category = "Grab") FVector AimPoint(const AActor* Ignore) const;
	UFUNCTION(BlueprintCallable, Category = "Grab") void DrawReticle(UCanvas* Canvas) const;

	void Release(bool bThrow);
	/** Where the pull stream ends (a hand, the gun). Unset: in front of the owner's chest. */
	TFunction<FVector()> StreamTarget;
	FVector GetStreamTarget() const;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void Deactivate() override;

private:
	void PostRenderHUD(class AHUD* HUD, UCanvas* Canvas);
	FDelegateHandle HudHandle;
public:
	/** True while a held or just-released piece is passing through the owner (see bPiecesBlockPawns). */
	bool IsPassingThrough(const UPrimitiveComponent* C) const { return Passers.ContainsByPredicate([C](const FPasser& P) { return P.Comp.Get() == C; }); }
private:
	TWeakObjectPtr<AActor> Held;
	TWeakObjectPtr<UPrimitiveComponent> HeldComp;
	FName HeldBone;
	FVector HoldBias = FVector::ZeroVector;   // a held ragdoll: accumulated pull against its sag
	bool bHeldKeepAlive = false;
	TWeakObjectPtr<AActor> Target;
	struct FThrown { TWeakObjectPtr<AActor> Piece; TWeakObjectPtr<UPrimitiveComponent> Comp; FName Bone; float T = 0; TArray<TWeakObjectPtr<AActor>> Struck; TWeakObjectPtr<UNiagaraComponent> Fx; };
	// the body that would be held for this actor at this point (a debris piece's mesh, or what a sliceable offers)
	UPrimitiveComponent* BodyOf(AActor* A, const FVector& Point, FName& OutBone) const;
	TArray<FThrown> Thrown;
	// a piece that blocks pawns passes through its holder while held, and after, until it is clear of them
	struct FPasser { TWeakObjectPtr<UPrimitiveComponent> Comp; ECollisionResponse Was = ECR_Block; };
	TArray<FPasser> Passers;
	void UpdatePassers();
	// effects
	struct FStream { TWeakObjectPtr<UNiagaraComponent> C; float T = 0; float Phase = 0; float Sign = 1; };
	TArray<FStream> Streams;
	float StreamTimer = 0;
	TWeakObjectPtr<UNiagaraComponent> HeldFx;
	void UpdateEffects(float Dt);
	static void FadeOut(UNiagaraComponent* C);
};
