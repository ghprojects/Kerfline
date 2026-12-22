// Kerf Slicer - the rewind: undo cuts. Aim at something you cut (any of its pieces) and hold the key: the
// pieces of its newest cut glow, fly back the way they came and fuse; keep holding and the cut before
// that is undone, and so on until it is whole again, back where it was first cut. A character that lost
// limbs gets them back (and is made whole; see IKfSliceable::KfRestoreWhole).
//
// Add it to a pawn. With Handle Input on it polls Key (G) on the owner's player controller; otherwise
// call BeginRewind / EndRewind yourself. It aims along the owner's view (KfView). The work is done by
// UKfSliceSubsystem (RewindStep); this component picks what to rewind, keeps to it while the key is held,
// and adds a light and the sounds.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "InputCoreTypes.h"
#include "KfSliceSubsystem.h"
#include "KfRewindComponent.generated.h"

class UPointLightComponent;

UENUM(BlueprintType)
enum class EKfRewindState : uint8
{
	Idle,        // the key is not held
	NoTarget,    // held, but nothing cut is under the crosshair
	Rewinding,   // pieces are flying back
	Done,        // held, and what it was rewinding is whole again (let go to rewind something else)
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FKfOnRewindRestored, AActor*, Restored);

UCLASS(ClassGroup = (KerfSlicer), meta = (BlueprintSpawnableComponent))
class KERFSLICER_API UKfRewindComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UKfRewindComponent();

	/** Poll Key on the owner's player controller. Off: call BeginRewind / EndRewind. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rewind") bool bHandleInput = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rewind") FKey Key = EKeys::G;
	/** How far it reaches along the view, cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rewind", meta = (ClampMin = "0")) float Range = 4500.f;
	/** A piece this far (cm) beside the crosshair line still counts as aimed at. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rewind", meta = (ClampMin = "0")) float AimRadius = 140.f;
	/** Volume of the built-in sounds (0: silent). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rewind", meta = (ClampMin = "0")) float SoundVolume = 0.55f;
	/** Brightness of the light that follows the pieces in flight (lumens; 0: none). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rewind", meta = (ClampMin = "0")) float LightLumens = 2200.f;

	/** Start rewinding what is under the crosshair (and keep to it until EndRewind). */
	UFUNCTION(BlueprintCallable, Category = "Rewind") void BeginRewind();
	/** Stop after the step in flight lands. */
	UFUNCTION(BlueprintCallable, Category = "Rewind") void EndRewind();
	UFUNCTION(BlueprintPure, Category = "Rewind") EKfRewindState GetState() const { return State; }
	UFUNCTION(BlueprintPure, Category = "Rewind") bool IsHeld() const { return bHeld; }
	/** Cuts left to undo on what it is rewinding. */
	UFUNCTION(BlueprintPure, Category = "Rewind") int32 GetCutsLeft() const;
	/** Where the pieces in flight are. */
	UFUNCTION(BlueprintPure, Category = "Rewind") FVector GetFocus() const;

	/** Each thing made whole while it rewinds. */
	UPROPERTY(BlueprintAssignable, Category = "Rewind") FKfOnRewindRestored OnRestored;

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	UFUNCTION() void HandleRewound(AActor* Restored);
	bool bHeld = false;
	EKfRewindState State = EKfRewindState::Idle;
	FKfRewindFamily Family;
	bool bMine = false;        // the step in flight is this component's
	float FuseSoundT = 0.f;
	float StuckT = 0.f;        // how long the next step has been refused
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> Light;
};
