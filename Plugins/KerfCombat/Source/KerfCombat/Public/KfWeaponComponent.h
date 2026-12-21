// Kerf Combat - base class for anything the weapon manager can equip.
//
// Subclass it in C++ or Blueprint and override the On... events; the Kf Weapon Manager on the same actor
// reads the player's input and calls them on whichever weapon is out. The Kf Cutter and the Kf Rifle are
// two. A weapon is active (ticking) only while equipped.
//
// It also holds what every gun shares: a magazine with a reserve and a timed reload (Ammo), and where
// shots leave the gun (Muzzle). Weapons in the same Slot are modes of one gun: pressing the slot key
// again (or the manager's Switch Mode key) swaps between them.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/TimerHandle.h"
#include "KfWeaponComponent.generated.h"

class USoundBase;
class UCanvas;
class UTexture2D;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FKfOnAmmoChanged, int32, Ammo, int32, Reserve);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FKfOnWeaponEvent);

UCLASS(Abstract, Blueprintable, ClassGroup = (KerfCombat))
class KERFCOMBAT_API UKfWeaponComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UKfWeaponComponent();

	/** Number key that selects it (1-9). Weapons sharing a number are modes of one gun. 0: the next free number, in component order. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon", meta = (ClampMin = "0", ClampMax = "9"))
	int32 Slot = 0;
	/** Name on the weapon wheel and in events. Empty: the component's name. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon")
	FText DisplayName;

	// ---- ammo
	/** Off: it never runs dry and never reloads. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ammo") bool bUsesAmmo = false;
	/** Shots per magazine. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ammo", meta = (EditCondition = "bUsesAmmo", ClampMin = "1")) int32 MagazineSize = 10;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ammo", meta = (EditCondition = "bUsesAmmo", ClampMin = "1")) int32 AmmoPerShot = 1;
	/** Most spare rounds carried (not counting the magazine). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ammo", meta = (EditCondition = "bUsesAmmo", ClampMin = "0")) int32 MaxReserve = 60;
	/** Spare rounds at the start. -1: Max Reserve. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ammo", meta = (EditCondition = "bUsesAmmo", ClampMin = "-1")) int32 StartingReserve = -1;
	/** The reserve never runs out (reloading still takes time). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ammo", meta = (EditCondition = "bUsesAmmo")) bool bInfiniteReserve = false;
	/** Seconds a reload takes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ammo", meta = (EditCondition = "bUsesAmmo", ClampMin = "0")) float ReloadTime = 1.5f;
	/** Reload by itself when the magazine runs dry. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ammo", meta = (EditCondition = "bUsesAmmo")) bool bAutoReload = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ammo", meta = (EditCondition = "bUsesAmmo")) TObjectPtr<USoundBase> ReloadSound;
	/** Played when it is fired empty. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ammo", meta = (EditCondition = "bUsesAmmo")) TObjectPtr<USoundBase> EmptySound;
	/** Draw the magazine count (and the reload's progress) beside the reticle. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ammo", meta = (EditCondition = "bUsesAmmo")) bool bDrawAmmo = true;

	UPROPERTY(BlueprintAssignable, Category = "Ammo") FKfOnAmmoChanged OnAmmoChanged;
	UPROPERTY(BlueprintAssignable, Category = "Ammo") FKfOnWeaponEvent OnReloadStarted;
	UPROPERTY(BlueprintAssignable, Category = "Ammo") FKfOnWeaponEvent OnReloadFinished;
	/** Fired with an empty magazine. */
	UPROPERTY(BlueprintAssignable, Category = "Ammo") FKfOnWeaponEvent OnEmpty;

	UFUNCTION(BlueprintPure, Category = "Ammo") int32 GetAmmo() const { return Ammo; }
	UFUNCTION(BlueprintPure, Category = "Ammo") int32 GetReserve() const { return Reserve; }
	UFUNCTION(BlueprintPure, Category = "Ammo") bool IsReloading() const { return bReloading; }
	/** 0..1 through the reload, 0 when not reloading. */
	UFUNCTION(BlueprintPure, Category = "Ammo") float GetReloadProgress() const;
	/** Enough rounds in the magazine for a shot, and not reloading. */
	UFUNCTION(BlueprintPure, Category = "Ammo") bool HasAmmoForShot() const;
	/** Take one shot's rounds. False (and a dry click, and maybe a reload) if it cannot fire. */
	UFUNCTION(BlueprintCallable, Category = "Ammo") bool ConsumeAmmo();
	/** Start reloading. False if the magazine is full, the reserve is empty or it is reloading already. */
	UFUNCTION(BlueprintCallable, Category = "Ammo") bool StartReload();
	UFUNCTION(BlueprintCallable, Category = "Ammo") void CancelReload();
	/** Add spare rounds (up to Max Reserve). */
	UFUNCTION(BlueprintCallable, Category = "Ammo") void AddAmmo(int32 Rounds);
	/** Full magazine and full reserve. */
	UFUNCTION(BlueprintCallable, Category = "Ammo") void RefillAmmo();
	UFUNCTION(BlueprintCallable, Category = "Ammo") void SetAmmo(int32 InMagazine, int32 InReserve);

	// ---- muzzle
	/** Where shots leave the gun. Unset: just below the camera. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon|Muzzle") TObjectPtr<USceneComponent> MuzzleComponent;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon|Muzzle") FName MuzzleSocket;
	UFUNCTION(BlueprintPure, Category = "Weapon") FVector GetMuzzleLocation() const;
	/** Called right before a shot (e.g. to pose the gun so the muzzle is where it will be drawn). */
	TFunction<void()> PreFire;
	/** Overrides the muzzle location. */
	TFunction<FVector()> MuzzleProvider;

	// ---- events from the manager
	/** Made the current weapon. Default: activates the component. */
	UFUNCTION(BlueprintNativeEvent, Category = "Weapon") void OnEquipped();
	/** Put away. Default: cancels a reload and deactivates the component. */
	UFUNCTION(BlueprintNativeEvent, Category = "Weapon") void OnUnequipped();
	UFUNCTION(BlueprintNativeEvent, Category = "Weapon") void OnFirePressed();
	UFUNCTION(BlueprintNativeEvent, Category = "Weapon") void OnFireReleased();
	/** Aim held (or toggled) on / off. */
	UFUNCTION(BlueprintNativeEvent, Category = "Weapon") void OnAimChanged(bool bAiming);
	/** The alt-mode key (middle mouse): a fire mode, a scope, the cutter's 90 degree flip... */
	UFUNCTION(BlueprintNativeEvent, Category = "Weapon") void OnAltMode();
	/** The reload key. Default: Start Reload. */
	UFUNCTION(BlueprintNativeEvent, Category = "Weapon") void OnReload();
	/** Mouse wheel while aiming (+1 up, -1 down). Return true to use it; false lets it switch weapons. */
	UFUNCTION(BlueprintNativeEvent, Category = "Weapon") bool OnWheelWhileAiming(int32 Steps);

	UFUNCTION(BlueprintPure, Category = "Weapon") bool IsEquipped() const { return bEquipped; }
	/** Driven by a Kf Weapon Manager (its own key handling, if any, is off). */
	UFUNCTION(BlueprintPure, Category = "Weapon") bool IsManaged() const { return bManaged; }
	UFUNCTION(BlueprintPure, Category = "Weapon") FText GetDisplayName() const;

	/** Its picture on the weapon wheel (white on transparent, tinted by the wheel). Empty: the weapon draws its own line icon. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon") TObjectPtr<UTexture2D> WheelIcon;
	/** Draw the weapon's icon centred on Center, about Size pixels across: Wheel Icon if set, otherwise Draw Wheel Glyph. */
	void DrawWheelIcon(UCanvas* Canvas, const FVector2D& Center, float Size, const FLinearColor& Color) const;
	/** A line drawing of the weapon for the wheel when it has no Wheel Icon. Default: its slot number. */
	virtual void DrawWheelGlyph(UCanvas* Canvas, const FVector2D& Center, float Size, const FLinearColor& Color) const;
	/** Helper for glyphs: a polyline in a -1..1 box (y down), scaled to Size/2 around Center and turned by Degrees. */
	static void DrawGlyphLines(UCanvas* Canvas, const FVector2D& Center, float Size, TConstArrayView<FVector2D> Points, const FLinearColor& Color, bool bClosed = false, float Degrees = 0.f);
	/** Draw the ammo count and reload ring for a reticle centred on the canvas. */
	UFUNCTION(BlueprintCallable, Category = "Ammo") void DrawAmmo(UCanvas* Canvas, FLinearColor Color) const;

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	// set by the manager
	bool bManaged = false;
	bool bEquipped = false;
	bool bSuppressReticle = false;   // e.g. while the grab holds something

protected:
	virtual void FinishReload();
	void AmmoChanged() { OnAmmoChanged.Broadcast(Ammo, Reserve); }
	int32 Ammo = 0;
	int32 Reserve = 0;
	bool bReloading = false;
	double ReloadStart = 0;
	FTimerHandle ReloadTimer;
};
