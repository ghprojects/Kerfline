// Kerfline - the Hollow: the station's monster with a sliceable body - the Reptilian monster pack's
// creature when the project has it, else Manny, tinted (KfMonster picks). Intact it is a GPU-skinned
// puppet posed from C++ (idle / walk / run clips + a hunched lurch); its attacks, flinches and deaths are
// borrowed clips (the Paragon melee minion's, else Manny's; see KfMonster). Cuts happen in its
// posed space; the piece holding the pelvis keeps animating, CPU-skinned, with a trimmed skeleton;
// everything else becomes rigid debris. It has a life bar: cuts and blows cost health, and it dies
// only when that runs out (losing a leg makes it crawl). A killed Hollow goes limp: a ragdoll (the body's
// physics asset on a skeletal mesh), pushed by the blow that killed it. The corpse stays a ragdoll you can
// shoot, cut and grab; past AKfGameMode::MaxRagdolls the oldest one is baked into one rigid piece. With
// no ragdoll (no physics asset, or -KfNoRagdoll) it plays a death fall and is baked where it lands.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "KfSliceable.h"
#include "KfBody.h"
#include "Tasks/Task.h"
#include "KfHollow.generated.h"

class UProceduralMeshComponent;
class UPoseableMeshComponent;
class USkeletalMeshComponent;
class UKfHealthComponent;

UCLASS()
class KERFLINE_API AKfHollow : public ACharacter, public IKfSliceable
{
	GENERATED_BODY()
public:
	AKfHollow();

	UPROPERTY(VisibleAnywhere) TObjectPtr<UPoseableMeshComponent> Puppet;   // intact body (GPU skinned)
	UPROPERTY(VisibleAnywhere) TObjectPtr<UProceduralMeshComponent> Body;  // wounded body (CPU skinned)
	UPROPERTY(VisibleAnywhere) TObjectPtr<UKfHealthComponent> Life;         // health, and the limbs it can lose (Kerf Combat)
	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> Ragdoll;       // the dead body, limp
	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> OldRagdoll;    // the uncut corpse, for the frame its replacement takes to pose

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void Tick(float DeltaSeconds) override;
	// bullets (and any other Unreal damage): health, a flinch, triple damage to the head
	virtual float TakeDamage(float Damage, struct FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;

	// IKfSliceable
	virtual bool KfRayHit(const FVector& Origin, const FVector& Dir, double MaxDist, double& OutDist) override;
	virtual FBox KfBounds() const override;
	virtual bool KfPrepareSlice(const FVector& WorldN, double WorldD, FKfSliceJob& Job) override;
	virtual void KfApplySlice(FKfSliceJob& Job) override;
	virtual UPrimitiveComponent* KfGrabBody(const FVector& Point, FName& OutBone) override; // a corpse: the limb at Point
	// the rewind: once every piece it lost has flown back, a fresh, whole Hollow takes its place (standing,
	// at full health - a corpse comes back too), and this one goes
	virtual bool KfCanRestoreWhole() const override;
	virtual AActor* KfRestoreWhole() override;
	virtual FVector KfRewindAnchor() const override { return PelvisWorld(); }

	void Die(const FVector& Impulse);
	void KnockBack(const FVector& Velocity, float Damage); // struck by a thrown object: hurt, stagger, shoved
	// Life: every cut and blow costs health; the Hollow dies only when it runs out. Losing a leg puts it
	// on the floor, crawling on its arms (or wriggling without them).
	void Hurt(float Damage, const FVector& Impulse);
	float GetHealth() const;
	static constexpr float MaxHealth = 100.f;
	bool IsCrawling() const { return bCrawl; }
	bool HasLegs() const { return bHasLegs; }
	FVector HeadWorld() const;   // the head (or the top of what is left), for the life bar
	bool IsDead() const { return bDead; }
	bool CanAttack() const { return bHasArms; }
	float AttackProgress() const;   // 0..1 through the current attack, < 0 when not attacking
	int32 CurrentAttack() const { return AttackIdx; }
	// A flinch from a blow travelling this way (world): Strength 0..1 scales it. A fresh flinch is not
	// restarted by every bullet.
	void React(const FVector& TravelDir, float Strength);
	bool IsReacting() const { return ReactDir >= 0; }
	bool IsDying() const { return bDying; }       // dead, playing its fall (not yet a rigid piece)
	int32 DeathClip() const { return DeathIdx; }
	bool IsRagdoll() const { return bRagdoll; }      // dead and limp: a ragdoll corpse
	void RetireCorpse();                             // the corpse becomes one rigid piece (to free a ragdoll slot)
	float GetDeathTime() const { return DeathTime; }
	bool WasRagdoll() const { return bWasRagdoll; }
	int32 RagdollBodies() const;
	FVector PelvisWorld() const;                    // wherever the body is drawn: puppet, CPU body or ragdoll
	int32 BleedingStumps() const { return Bleeds.Num(); }
	int32 LimbsLost() const { return Limbs; }

	FKfSkinnedBody Rig;
	bool bFrozen = false;     // smoke test: hold still in a fixed pose
	bool bArmOutTest = false; // smoke test: right arm held straight out to the side
	bool IsIntact() const { return bIntact; }
	bool IsGpuBody() const { return bGpuBody; }
	// largest distance (cm) between where the GPU skeletal mesh and the CPU palette put a test point
	// near each skinning bone; < 0 when the body is not GPU skinned
	double GpuPoseError() const;
	FTransform BodyTransform() const;   // component space of the rig, in the world
	// Walk to this point first, then come for the player (spawned behind a door: through it, not into
	// the wall beside it).
	void SetEntryPoint(const FVector& P) { EntryPoint = P; bEntry = true; }
	double BodyScale() const { return Scale; }   // standing height / 180 cm (reach, head size)

private:
	void Animate(float Dt);
	void Think(float Dt);
	void RefreshCapabilities();
	void StartCrawling();
	void PlaceBody();          // body components: upright, or tipped forward onto the floor (CrawlW)

	bool bBusy = false;
	bool bIntact = true;
	bool bGpuBody = false;     // wounded, and drawn by a runtime skeletal mesh on Puppet (else the CPU-skinned Body)
	const USceneComponent* DrawnBody() const;
	float IdleTime = 0, WalkTime = 0;
	TArray<FTransform> Pose, PoseTmp, PoseTmp2;
	double StridePhase = 0;    // 0..1 through the walk / run cycle (both clips share it)
	double Scale = 1.0;
	FVector EntryPoint = FVector::ZeroVector;
	bool bEntry = false;
	// On a level with a navmesh (a premade map) it follows a path to its target instead of walking
	// straight at it: round walls, up ramps and stairs, across bridges. Re-planned a few times a second.
	FVector ChaseDir(const FVector& Target, float Dt);
	TArray<FVector> PathPts;
	int32 PathIdx = 0;
	float RepathT = 0;
	float StuckT = 0;
public:
	int32 GetPathPoints() const { return PathPts.Num(); }   // smoke test
private:
	bool bDead = false;
	bool bHasArms = true;
	int32 Limbs = 0;
	float Phase = 0;
	float AttackTimer = 0;     // > 0 while an attack plays
	float AttackLen = 0.9f;    // seconds of the current attack clip
	float AttackHitFrac = 0.55f;
	int32 AttackIdx = 0;
	int32 ReactDir = -1;       // KfMonster::EReact while flinching
	float ReactT = 0, ReactLen = 0, ReactW = 0;
	bool bDying = false;       // playing the death clip
	float DyingT = 0, DeathLen = 0;
	int32 DeathIdx = -1;
	TArray<FTransform> DeathFrom;
	float BaseSpeed = 190.f;
	bool bCharger = true;      // runs the last stretch at you
	void StartBake();
	// ragdoll: at death a physics skeletal mesh takes over from the pose, and keeps the body from then on
	bool StartRagdoll(const FVector& Impulse);
	// a skeletal mesh simulating M's physics asset, each body starting at Xf (world) with velocity Vel, by bone
	bool MakeRagdoll(USkeletalMesh* M, const TMap<FName, FTransform>& Xf, const TMap<FName, FVector>& Vel);
	void SyncRigFromRagdoll();
	void ApplyCorpseCut(FKfSliceJob& Job);  // the rig follows the bodies (ray tests and cuts see the corpse as it lies)
	void EndRagdoll();
	bool bRagdoll = false, bWasRagdoll = false;
	float RagdollT = 0, DeathTime = 0, StillT = 0;
	bool bPalStill = false;
	TArray<int32> RagBone;     // rig bone -> ragdoll mesh bone
	FTransform CorpseXf = FTransform::Identity;  // the rig's frame while it is a corpse
	// a stump keeps spurting for a moment after a cut: where (in the frame of the nearest rig bone) and which way
	struct FBleed { int32 Bone = -1; FVector Local = FVector::ZeroVector, LocalDir = FVector::ZeroVector; float T = 0; int32 Left = 0; };
	TArray<FBleed> Bleeds;
	void AddBleed(const FVector& WorldPoint, const FVector& WorldDir, int32 Beats);
	// a corpse the player walks into is shoved along: the limbs touched pushed out of the way, the rest dragged by the joints
	bool ShoveFromPlayer();
public:
	int32 ShoveCount() const { return Shoves; }
private:
	int32 Shoves = 0;
	void TickBleeds(float Dt);
	FVector ChestWorld() const;
	float AttackCooldown = 1.0f;
	bool bAttackLanded = false;
	float Stagger = 0;
	// death: the posed body is skinned and baked (hull, mass) off the game thread
	UE::Tasks::TTask<TSharedPtr<Kf::FFragment, ESPMode::ThreadSafe>> BakeTask;
	bool bBaking = false;
	FVector DeathVelocity = FVector::ZeroVector;
	void FinishDeath();
	bool bHasLegs = true;
	bool bCrawl = false;
	float CrawlW = 0;          // 0 standing .. 1 lying flat
	double CrawlPhase = 0;
	float LungeTimer = 0;      // crawling attack: a grab at the legs
	double PelvisRestZ = 95.0; // pelvis height of the standing pose (body space)
	float Seed = 0;
};
