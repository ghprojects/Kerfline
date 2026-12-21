// Kerf Combat - the weapon manager: one place that reads the player's weapon input and routes it.
//
// Add it to a pawn together with weapons (your own Kf Weapon subclasses, or Kerf Slicer's Kf Cutter and
// Kf Rifle) and optionally a hold ability (any component implementing Kf Hold Ability, e.g. Kf Grab). Default layout (standard shooter controls):
//   Left mouse fire          Right mouse aim (hold, or toggle)     Middle mouse weapon alt-mode
//   R reload                 1-9 weapon slots                      Mouse wheel next / previous weapon
//   Q last weapon            Hold Tab weapon wheel                 (the wheel turns the cut while the cutter aims)
//   The weapon wheel: hold Tab, move the mouse (or right stick) towards a weapon, release Tab or click to
//   take it; right mouse closes it without changing. Time slows while it is open (single player only).
//   B switch mode: weapons that share a slot are modes of one gun (pressing the slot key again does it too)
//   Hold E grab what is under the crosshair: left mouse throws it, letting go of E drops it
//   V melee (an event: your game plays the attack)
// Input uses Enhanced Input when the project does (Project Settings > Input > Default Classes), with
// actions and a mapping context built from Keys, or your own. Otherwise it reads the same keys directly.
// Movement, jumping and looking stay with your pawn.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "InputCoreTypes.h"
#include "KfWeaponManagerComponent.generated.h"

class UKfWeaponComponent;
class UInputAction;
class UInputMappingContext;
class UEnhancedInputComponent;
class APlayerController;
class AHUD;
class UCanvas;
class USoundBase;

USTRUCT(BlueprintType)
struct KERFCOMBAT_API FKfWeaponKeys
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Keys") FKey Fire = EKeys::LeftMouseButton;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Keys") FKey Aim = EKeys::RightMouseButton;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Keys") FKey AltMode = EKeys::MiddleMouseButton;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Keys") FKey Reload = EKeys::R;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Keys") FKey NextWeapon = EKeys::MouseScrollDown;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Keys") FKey PreviousWeapon = EKeys::MouseScrollUp;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Keys") FKey LastWeapon = EKeys::Q;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Keys") FKey WeaponWheel = EKeys::Tab;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Keys") FKey Grab = EKeys::E;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Keys") FKey Melee = EKeys::V;
	/** Next weapon in the same slot (another mode of the same gun). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Keys") FKey SwitchMode = EKeys::B;
	/** Slot 1, 2, ... */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Keys") TArray<FKey> Slots = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine };
};

/** Your own Enhanced Input actions (e.g. for a rebinding menu). Each one left empty is made from Keys. */
USTRUCT(BlueprintType)
struct KERFCOMBAT_API FKfWeaponActions
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Actions") TObjectPtr<UInputAction> Fire;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Actions") TObjectPtr<UInputAction> Aim;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Actions") TObjectPtr<UInputAction> AltMode;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Actions") TObjectPtr<UInputAction> Reload;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Actions") TObjectPtr<UInputAction> NextWeapon;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Actions") TObjectPtr<UInputAction> PreviousWeapon;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Actions") TObjectPtr<UInputAction> LastWeapon;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Actions") TObjectPtr<UInputAction> WeaponWheel;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Actions") TObjectPtr<UInputAction> Grab;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Actions") TObjectPtr<UInputAction> Melee;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Actions") TObjectPtr<UInputAction> SwitchMode;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Actions") TArray<TObjectPtr<UInputAction>> Slots;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FKfOnWeaponChanged, UKfWeaponComponent*, NewWeapon, UKfWeaponComponent*, OldWeapon);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FKfOnMelee);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FKfOnWeaponWheel, bool, bOpen);

UCLASS(ClassGroup = (KerfCombat), meta = (BlueprintSpawnableComponent, DisplayName = "Kf Weapon Manager"))
class KERFCOMBAT_API UKfWeaponManagerComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UKfWeaponManagerComponent();

	// ---- input
	/** Read the owning player's input. Off: call the functions below yourself. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input") bool bHandleInput = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input") FKfWeaponKeys Keys;
	/** Optional: your own mapping context, added too (put the keys for your own Actions in it). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input|Enhanced Input") TObjectPtr<UInputMappingContext> MappingContext;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input|Enhanced Input") FKfWeaponActions Actions;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input|Enhanced Input") int32 MappingPriority = 1;
	/** Right mouse toggles aiming instead of holding it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input") bool bToggleAim = false;

	// ---- hold ability (grab)
	/** Use the hold ability on this actor (a component implementing Kf Hold Ability, e.g. Kf Grab) with any weapon out, on the grab key. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grab") bool bGrabAbility = true;

	// ---- weapon wheel
	/** Draw the wheel (off: draw your own from On Weapon Wheel, Get Wheel Hover and Get Weapons). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon Wheel") bool bDrawWeaponWheel = true;
	/** Outer radius on a 1080 pixel tall screen (scaled with the screen). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon Wheel", meta = (ClampMin = "60")) float WheelRadius = 250.f;
	/** Inner radius as a fraction of the outer: the hole in the middle that shows the weapon's name. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon Wheel", meta = (ClampMin = "0.2", ClampMax = "0.8")) float WheelInnerFraction = 0.45f;
	/** How far the wheel's pointer moves for the mouse's motion (in the player's look units). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon Wheel", meta = (ClampMin = "0.1")) float WheelMouseSpeed = 14.f;
	/** How far (fraction of the inner radius) the pointer must leave the centre to pick a slice. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon Wheel", meta = (ClampMin = "0.05", ClampMax = "1")) float WheelDeadZone = 0.3f;
	/** Game speed while the wheel is open (1: no slow-down). Only in single player. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon Wheel", meta = (ClampMin = "0.01", ClampMax = "1")) float WheelTimeDilation = 0.25f;
	/** A left click picks the pointed-at weapon at once (as well as releasing the wheel key). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon Wheel") bool bWheelClickPicks = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon Wheel") FLinearColor WheelColor = FLinearColor(0.78f, 0.84f, 0.9f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon Wheel") FLinearColor WheelHighlight = FLinearColor(0.3f, 1.f, 0.9f);
	/** The slices' fill. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon Wheel") FLinearColor WheelBackground = FLinearColor(0.002f, 0.003f, 0.005f, 0.72f);
	/** Played (2D) when the pointer moves onto another weapon, and when one is taken. Empty: the built-in sounds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon Wheel") TObjectPtr<USoundBase> WheelHoverSound;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon Wheel") TObjectPtr<USoundBase> WheelPickSound;
	/** With no sound set, play the plugin's own: a tick per slice (a little higher round the wheel) and a chime on taking one. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon Wheel") bool bBuiltInWheelSounds = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon Wheel", meta = (ClampMin = "0", ClampMax = "2")) float WheelSoundVolume = 0.6f;

	// ---- events
	UPROPERTY(BlueprintAssignable, Category = "Weapons") FKfOnWeaponChanged OnWeaponChanged;
	/** The melee key: play your quick attack. */
	UPROPERTY(BlueprintAssignable, Category = "Weapons") FKfOnMelee OnMelee;
	UPROPERTY(BlueprintAssignable, Category = "Weapons") FKfOnWeaponWheel OnWeaponWheel;

	// ---- weapons
	/** Find the weapons on the owner again (call after adding or removing one). */
	UFUNCTION(BlueprintCallable, Category = "Weapons") void RefreshWeapons();
	UFUNCTION(BlueprintCallable, Category = "Weapons") void EquipWeapon(UKfWeaponComponent* Weapon);
	/** Equip the weapon in this slot (1-9): the mode used last, or the next mode if the slot is already out. False if the slot is empty. */
	UFUNCTION(BlueprintCallable, Category = "Weapons") bool EquipSlot(int32 SlotNumber);
	/** Next (+1) or previous (-1) weapon, wrapping round. */
	UFUNCTION(BlueprintCallable, Category = "Weapons") void CycleWeapon(int32 Direction);
	UFUNCTION(BlueprintCallable, Category = "Weapons") void SwapToLastWeapon();
	/** The next weapon sharing the current one's slot (the gun's next mode). False if it has no other mode. */
	UFUNCTION(BlueprintCallable, Category = "Weapons") bool SwitchMode();
	/** The weapons with this slot number, in order. */
	UFUNCTION(BlueprintPure, Category = "Weapons") TArray<UKfWeaponComponent*> GetWeaponsInSlot(int32 SlotNumber) const;
	UFUNCTION(BlueprintPure, Category = "Weapons") UKfWeaponComponent* GetCurrentWeapon() const { return Current; }
	/** In slot order. */
	UFUNCTION(BlueprintPure, Category = "Weapons") TArray<UKfWeaponComponent*> GetWeapons() const;
	UFUNCTION(BlueprintPure, Category = "Weapons") bool IsAiming() const { return bAim; }
	UFUNCTION(BlueprintPure, Category = "Weapons") bool IsWeaponWheelOpen() const { return bWheelOpen; }
	/** The weapon the open wheel points at (null: none yet). */
	UFUNCTION(BlueprintPure, Category = "Weapon Wheel") UKfWeaponComponent* GetWheelHover() const;
	/** Point the open wheel in a direction (screen space, x right, y up), like a gamepad stick. */
	UFUNCTION(BlueprintCallable, Category = "Weapon Wheel") void PointWheel(FVector2D Direction);
	/** Point the open wheel at this weapon's slice. */
	UFUNCTION(BlueprintCallable, Category = "Weapon Wheel") void PointWheelAt(UKfWeaponComponent* Weapon);
	/** Close the wheel without changing weapon. */
	UFUNCTION(BlueprintCallable, Category = "Weapon Wheel") void CancelWeaponWheel();
	/** How many hover and pick sounds the wheel has played (for tests). */
	int32 WheelHoverSounds() const { return HoverSounds; }
	int32 WheelPickSounds() const { return PickSounds; }
	/** The component used as the hold ability (implements Kf Hold Ability), or null. */
	UFUNCTION(BlueprintPure, Category = "Weapons") UActorComponent* GetHoldAbility() const { return HoldComp; }

	// ---- the actions (what the keys do; call them yourself when Handle Input is off)
	UFUNCTION(BlueprintCallable, Category = "Weapons|Actions") void FireInput(bool bPressed);
	UFUNCTION(BlueprintCallable, Category = "Weapons|Actions") void AimInput(bool bPressed);
	UFUNCTION(BlueprintCallable, Category = "Weapons|Actions") void AltModeInput();
	UFUNCTION(BlueprintCallable, Category = "Weapons|Actions") void ReloadInput();
	/** Mouse wheel: +1 up, -1 down. While aiming the weapon may use it; otherwise it switches weapons. */
	UFUNCTION(BlueprintCallable, Category = "Weapons|Actions") void WheelInput(int32 Steps);
	UFUNCTION(BlueprintCallable, Category = "Weapons|Actions") void WeaponWheelInput(bool bPressed);
	UFUNCTION(BlueprintCallable, Category = "Weapons|Actions") void GrabInput(bool bPressed);
	UFUNCTION(BlueprintCallable, Category = "Weapons|Actions") void MeleeInput();
	UFUNCTION(BlueprintCallable, Category = "Weapons|Actions") void SwitchModeInput() { if (!bWheelOpen) SwitchMode(); }

	/** Whether input currently comes through Enhanced Input (else keys are read directly). */
	UFUNCTION(BlueprintPure, Category = "Input") bool IsUsingEnhancedInput() const { return bEnhanced; }

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	void BindInput(APlayerController* PC);
	void UnbindInput();
	void PollKeys(APlayerController* PC);
	void SetWheelOpen(bool bOpen, bool bTake = true);
	void UpdateWheelPick();
	void SetTimeSlowed(bool bSlow);
	void PostRenderHUD(AHUD* HUD, UCanvas* Canvas);
	void SlotInput(int32 Index) { EquipSlot(Index + 1); }
	void WheelUp() { WheelInput(1); }
	void WheelDown() { WheelInput(-1); }
	void FirePressed() { FireInput(true); }
	void FireReleased() { FireInput(false); }
	void AimPressed() { AimInput(true); }
	void AimReleased() { AimInput(false); }
	void WheelPressed() { WeaponWheelInput(true); }
	void WheelReleased() { WeaponWheelInput(false); }
	void GrabPressed() { GrabInput(true); }
	void GrabReleased() { GrabInput(false); }

	UPROPERTY(Transient) TArray<TObjectPtr<UKfWeaponComponent>> Weapons;
	UPROPERTY(Transient) TObjectPtr<UKfWeaponComponent> Current;
	UPROPERTY(Transient) TObjectPtr<UKfWeaponComponent> Last;
	TMap<int32, TWeakObjectPtr<UKfWeaponComponent>> SlotLast;   // the mode each slot was last used in
	UPROPERTY(Transient) TObjectPtr<UActorComponent> HoldComp;
	class IKfHoldAbility* Hold() const;
	UPROPERTY(Transient) TObjectPtr<UEnhancedInputComponent> InputComp;
	UPROPERTY(Transient) TObjectPtr<UInputMappingContext> OwnContext;
	UPROPERTY(Transient) FKfWeaponActions Live;    // the actions in use (yours or made from Keys)
	TWeakObjectPtr<APlayerController> BoundPC;
	FDelegateHandle HudHandle;
	bool bEnhanced = false;
	bool bAim = false;
	bool bFireHeld = false;
	bool bFireSwallowed = false;  // this press threw what the grab held: its release is not the weapon's
	bool bWheelOpen = false;
	FVector2D WheelVec = FVector2D::ZeroVector;   // the pointer, in wheel pixels from the centre (y down)
	int32 WheelPick = -1;
	float WheelAnim = 0.f;                       // 0..1 opening, in real time
	bool bTimeSlowed = false;
	float SavedDilation = 1.f;
	int32 HoverSounds = 0;
	int32 PickSounds = 0;
};
