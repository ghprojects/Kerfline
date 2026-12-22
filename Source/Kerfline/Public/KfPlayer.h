// Kerfline - the player: Wraith (Paragon: Wraith asset pack), over the shoulder, carrying two tools.
//  * Kerf Cutter - Wraith's rifle (part of his mesh) throws a flat fan of cutting light from its muzzle.
//    Shift aims. While aiming, holding the left button spins the reticle by itself (clockwise, at
//    FanSpinSpeed of the top speed); letting go fires at the angle it reached. A quick click just
//    fires at the current angle. The angle is kept. The fan's roll is the cut
//    orientation (R flips horizontal/vertical, mouse wheel rolls it in 15 degree steps).
//  * Kinetic grab (hold E, with any weapon out) - pulls the loose object under the crosshair (a prop or a
//    cut piece) to float in front of you; left click throws it at the crosshair, letting go of E drops it.
//  * Sword - a mono-edge blade; each slash cuts along the direction you move the mouse while swinging.
//  * Rewind (hold G) - what you cut flies back together, newest cut first (Kerf Slicer's UKfRewindComponent);
//    a Hollow gets its limbs back and stands up whole.
// Weapons are the Kerf Slicer plugin's: a UKfWeaponManagerComponent routes the standard shooter layout
// (LMB fire, RMB aim, MMB alt-mode, 1-9 / wheel / Q / hold Tab to switch, hold E grab, V melee) to the
// gun (slot 1: the cutter, UKfCutterComponent, and the assault rifle, UKfRifleComponent - two modes of
// Wraith's rifle, swapped with 1 again or B) and the sword (UKfSwordWeapon, slot 2); R reloads. Tune
// them on this actor's components.
// Movement and looking are polled here: WASD, Space jump, Shift sprint.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "KfBody.h"
#include "KfManny.h"
#include "KfCutterComponent.h"
#include "KfGrabComponent.h"
#include "KfWeaponManagerComponent.h"
#include "KfRifleComponent.h"
#include "KfRewindComponent.h"
#include "KfPlayer.generated.h"

class UProceduralMeshComponent;
class USpringArmComponent;
class UCameraComponent;
class UPointLightComponent;
class AKfDebris;

UENUM()
enum class EKfWeapon : uint8 { Cutter, Rifle, Sword };

UCLASS()
class KERFLINE_API AKfPlayer : public ACharacter
{
	GENERATED_BODY()
public:
	AKfPlayer();

	UPROPERTY(VisibleAnywhere) TObjectPtr<USpringArmComponent> Arm;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UCameraComponent> Camera;
	UPROPERTY(VisibleAnywhere) TObjectPtr<class UPoseableMeshComponent> Body;   // Wraith, posed from C++
	UPROPERTY(VisibleAnywhere) TObjectPtr<UProceduralMeshComponent> CutterMesh; // only if Wraith is missing (Manny stand-in)
	UPROPERTY(VisibleAnywhere) TObjectPtr<UProceduralMeshComponent> SwordMesh;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UProceduralMeshComponent> StandIn;    // only with neither Wraith nor Manny: a code-built figure
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPointLightComponent> Lamp;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Kerfline") TObjectPtr<UKfCutterComponent> Cutter;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Kerfline") TObjectPtr<UKfRifleComponent> Rifle;   // the same gun, slot 1's other mode
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Kerfline") TObjectPtr<UKfGrabComponent> Grabber;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Kerfline") TObjectPtr<UKfRewindComponent> Rewind;   // hold G
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Kerfline") TObjectPtr<class UKfSwordWeapon> SwordWeapon;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Kerfline") TObjectPtr<UKfWeaponManagerComponent> Weapons;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Kerfline") TObjectPtr<class UKfHealthComponent> Life;   // integrity: regenerates after 4 s without a hit

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	void TakeHit(float Damage, const FVector& From);
	bool IsDead() const;
	float GetHealth() const;

	// HUD
	EKfWeapon Weapon = EKfWeapon::Cutter;
	float HurtFlash = 0;
	bool bAiming = false;       // the gun is aimed (camera closes in)
	bool bShowHelp = true;
	FString LastAction;
	// F while holding something with the grab: hurl it to be pinned by lightning where it strikes (KfPin)
	class AKfPin* PinThrow();

	// Kerf Cutter shortcuts (automation)
	int32 FireCutter() { return Cutter->Fire(); }
	void RollFan(int32 Steps) { Cutter->RollFan(Steps); }
	void SelectWeapon(EKfWeapon W);
	void StartSwing(bool bHeavy);   // the sword (slot 2) and the melee key
	bool IsSwinging() const { return SwingT >= 0; }

	// automation (smoke test): swing the sword along a given direction
	void SwingSwordWorld(const FVector& Forward, const FVector& SwingDir, bool bHeavy = false);
	int32 CurrentSwing() const { return SwingT >= 0 ? SwingIdx : -1; }   // KfWraith::Swings() index, -1 = drawn in code
	// what the body is playing on top of locomotion (smoke test): air, landing, flinch, death
	bool IsInAirPose() const { return AirW > 0.5f; }
	bool IsLanding() const { return LandT >= 0; }
	bool IsFlinching() const { return HitClip >= 0; }
	bool IsPlayingDeath() const { return DeathClip >= 0; }
	// automation: angle between the rifle barrel and the line from the muzzle to the aim point (-1 = no
	// rifle), and the muzzle's distance from the right hand
	double RifleAimErrorDeg(double& OutMuzzleToHand) const;
	bool HasRifle() const { return bRifle; }

	// ---- jetpack: hold Space in the air. Space pressed while airborne thrusts at once; held on after a
	// jump, it takes over from the jump. A tank lasts JetSeconds and refills on the ground.
	UPROPERTY(EditAnywhere, Category = "Kerfline|Jetpack", meta = (ClampMin = "0.5")) float JetSeconds = 4.f;
	UPROPERTY(EditAnywhere, Category = "Kerfline|Jetpack", meta = (ClampMin = "0.1")) float JetRefillSeconds = 2.5f;
	UPROPERTY(EditAnywhere, Category = "Kerfline|Jetpack") float JetMaxRise = 550.f;      // climb speed, cm/s
	float GetJetFuel() const { return JetFuel; }     // 0..1
	bool IsJetting() const { return bJetting; }
	UFUNCTION(Exec) void KfJetDemo();   // dev: jump and hold the jetpack for 2.5 s, with screenshots

private:
	void SetupJetpack();
	void UpdateJetpack(APlayerController* PC, float Dt);
	float JetFuel = 1.f, JetHeld = 0.f, JetGround = 0.f, JetFxT = 0.f, JetLevel = 0.f;
	bool bJetting = false, bJetArmed = false;
	float JetDemoT = -1.f;
	UPROPERTY() TArray<TObjectPtr<class UStaticMeshComponent>> JetFlames;
	UPROPERTY() TObjectPtr<UPointLightComponent> JetLight;
	UPROPERTY() TObjectPtr<class UAudioComponent> JetAudio;

	void HandleInput(float Dt);
	void UpdateWeapons(float Dt);
	void Animate(float Dt);
	void AttachWeapons();
	void SwordHit();
	FVector AimPoint(FVector& OutCamLoc, FVector& OutCamDir) const;
	FVector FanAxisWorld() const;
	FVector MuzzleWorld() const;            // where the beam leaves the gun
	UFUNCTION() void HandleCutterFired(int32 Targets, FVector PlaneNormal);
	UFUNCTION() void HandleRifleShot(AActor* HitActor, FVector HitLocation, FVector Direction);
	void LoadEffects();             // the optional effect packs (ArrowTrail, NW_MuzzleFX), if the project has them
	UFUNCTION() void HandleWeaponChanged(UKfWeaponComponent* NewWeapon, UKfWeaponComponent* OldWeapon);
	UFUNCTION() void HandleMelee();
	bool SwordShown() const { return Weapon == EKfWeapon::Sword || SwingT >= 0; }
	UFUNCTION() void HandleGrab(AActor* Piece, bool bThrown);
	UFUNCTION() void HandleThrownImpact(AActor* Piece, AActor* HitActor, FVector Velocity);
	void AimRifle(const FVector3d& AimComp); // turn the spine until the barrel points at AimComp

	FKfSkinnedBody Rig;          // pose only (the player is not sliceable)
	// the character's clip set: Wraith (rifle in his mesh) or, if his assets are missing, Manny
	const KfAnim::FData* Char = nullptr;
	bool bRifle = false;         // the gun is part of the body mesh (Wraith)
	int32 GunIdle = 0, GunJog[4] = { 0, 0, 0, 0 }, RelaxIdle = 0, RelaxJog[4] = { 0, 0, 0, 0 };
	TArray<int32> Spine;         // the upper spine bones that turn the torso
	int32 ShownWeapon = -1;
	float Recoil = 0;
	float Phase = 0;
	double LocoPhase = 0;        // shared stride phase of the blended locomotion clips
	float IdleTime = 0;
	TArray<FTransform> Pose, PoseTmp, PoseLoco;
	FVector CachedAim = FVector::ZeroVector;  // aim point, found once per frame
	FVector CachedCamLoc = FVector::ZeroVector, CachedCamDir = FVector::ForwardVector;
	// sword swing
	float SwingT = -1;          // 0..1 while swinging
	float SwingDuration = 0.32f;
	bool bSwingHit = false;
	FVector SwingForward = FVector::ForwardVector, SwingDir = FVector::RightVector;
	float LastSwingSign = 1;
	int32 SwingIdx = -1;        // the minion strike playing (KfWraith::Swings), -1 = the code-drawn arm sweep
	float SwingHitAt = 0.45f;   // SwingT at which the blade cuts
	FVector2D SwingWant = FVector2D(1, 0);   // the slash direction in the actor's frame (right, up)
	FVector BladeMove = FVector::ZeroVector, PrevHand = FVector::ZeroVector;   // body space: the edge leads the hand
	// Wraith's own clips on top of locomotion
	float AirT = 0, AirW = 0, LandT = -1;
	int32 HitClip = -1;
	float HitT = 0;
	int32 DeathClip = -1;
	float DeathT = 0;
	TArray<FVector2D> MouseHistory; // (dx, dy) per frame, last ~0.15 s
	TArray<float> MouseHistoryDt;
};
