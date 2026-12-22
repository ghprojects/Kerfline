// Kerfline - animated characters made from skeletal mesh assets.
//
//  * KfAnim (Kerf Slicer plugin): the generic loader.
//  * KfManny: the engine's template mannequin (/Game/Characters/Mannequins).
//  * KfOpenMan: the open character that ships with the repository (Content/Kerfline/Characters/OpenMan,
//    CC0, built by Tools/OpenMan/build_openman.py): a realistic man on mannequin bone names, with his own
//    idle, walk, runs in four directions (also holding a gun) and a strike. Not a pack: always there.
//  * KfMonster: the Hollows' body - the Reptilian monster pack (/Game/Reptilian_monster) when the project
//    has it, else the open character (pallid skin), else Manny. Intact Hollows draw forced to the slicing LOD, so the sliced pieces are exactly
//    what was on screen.
//  * KfWraith: Paragon: Wraith (/Game/ParagonWraith) - the player. His rifle is part of his mesh
//    (its own material slot); it is the Kerf Cutter, the beam leaves its Muzzle_01 socket.
//  * KfMinion: the Paragon: Minions pack's melee minion (/Game/ParagonMinions) - not shown, only a source
//    of clips: its sword attacks, flinches and deaths are carried onto the Hollows and Wraith with
//    KfAnim::FRetarget (Manny's are the fallback for the Hollows).
#pragma once

#include "CoreMinimal.h"
#include "KfAnim.h"

namespace KfManny
{
	using FData = KfAnim::FData;
	enum EClip : int32
	{
		Idle, Walk, Attack,
		JogF, JogB, JogL, JogR,                       // unarmed
		PistolIdle, PistolJogF, PistolJogB, PistolJogL, PistolJogR,
		ClipCount
	};

	constexpr int32 SliceLOD = 1;

	// Loads everything on first use (game thread). Check bValid.
	const FData& Get();
	TSharedPtr<Kf::FSlMesh, ESPMode::ThreadSafe> BuildSliceable(const TArray<uint16>& MaterialOfSlot);
	inline void Sample(int32 Clip, double Time, TArray<FTransform>& Out) { KfAnim::Sample(Get(), Clip, Time, Out); }
	inline void Blend(TArray<FTransform>& A, const TArray<FTransform>& B, float W) { KfAnim::Blend(A, B, W); }
	// Make a poseable component draw Manny (at the slicing LOD if asked).
	inline void SetupPuppet(UPoseableMeshComponent* C, bool bForceSliceLOD) { KfAnim::SetupPuppet(Get(), C, bForceSliceLOD ? SliceLOD : -1); }
	inline void PushPose(const FKfSkinnedBody& Rig, UPoseableMeshComponent* C) { KfAnim::PushPose(Rig, C); }
}

// Pose helpers shared by the characters.
namespace KfPose
{
	// 1 for spine_01 and every bone below it in the hierarchy (spine, arms, neck, head), else 0.
	TArray<float> UpperBodyMask(const KfAnim::FData& D);
	// A = blend of A and B per bone: weight W * Mask where Mask > 0, W * Lower where it is 0.
	void BlendMasked(TArray<FTransform>& A, const TArray<FTransform>& B, float W, const TArray<float>& Mask, float Lower);
}

namespace KfMinion
{
	using FData = KfAnim::FData;
	enum EClip : int32
	{
		Idle,
		FirstAttack, NumAttacks = 14,                 // A-D, the A-E set, the B-E set: sword strikes, both blades
		FirstReact = FirstAttack + NumAttacks,        // front, back, left, right
		FirstDeath = FirstReact + 4, NumDeaths = 5,
		ClipCount = FirstDeath + NumDeaths
	};
	bool IsAvailable();                               // the pack is in the project
	const FData& Get();                               // loads on first use; check bValid
}

namespace KfOpenMan
{
	using FData = KfAnim::FData;
	enum EClip : int32
	{
		Idle, Walk, Run, RunBack, StrafeL, StrafeR,
		GunIdle, GunRun, GunRunBack, GunStrafeL, GunStrafeR,
		Attack, Attack2, Attack3,                       // the strike, a backhand, a two-handed smash
		ReactFront, ReactBack, ReactLeft, ReactRight,   // flinches, by the side the blow came from
		ClipCount
	};
	bool IsAvailable();                               // its assets are in the project
	const FData& Get();                               // loads on first use (game thread); check bValid
	// -KfOpenBody on the command line: the player and the Hollows use it even when the packs are there
	bool IsForced();
}

namespace KfMonster
{
	using FData = KfAnim::FData;
	enum EClip : int32 { Idle, Walk, Run, Attack, ClipCount };

	// Loads on first use (game thread): the reptile if its pack is in the project (and -KfManny is not on
	// the command line), else Manny. Check bValid.
	const FData& Get();
	bool IsReptile();
	bool IsOpenMan();
	const TCHAR* BodyName();                          // "Reptilian monster", "open character" or "Manny"
	float Length(int32 Clip);
	float GroundSpeed(int32 Clip);                    // cm/s of the planted foot, 0 if unknown
	// Local transforms of every bone of Get()'s skeleton. The reptile has no attack clip: Manny's punch
	// is sampled and its bone rotations copied over by name (both use the mannequin bone names).
	void Sample(int32 Clip, double Time, TArray<FTransform>& Out);
	inline void Blend(TArray<FTransform>& A, const TArray<FTransform>& B, float W) { KfAnim::Blend(A, B, W); }
	const TArray<uint16>& SlotMaterials();            // KfMat id of each material slot
	TSharedPtr<Kf::FSlMesh, ESPMode::ThreadSafe> BuildSliceable();
	inline void SetupPuppet(UPoseableMeshComponent* C) { KfAnim::SetupPuppet(Get(), C, Get().SliceLOD); }
	inline void PushPose(const FKfSkinnedBody& Rig, UPoseableMeshComponent* C) { KfAnim::PushPose(Rig, C); }
	double MeshYaw();                                 // yaw that turns the mesh to face the actor's +X

	// Borrowed actions: the melee minion's (KfMinion) when the project has the pack, else Manny's,
	// carried onto this skeleton. Times are seconds into the clip.
	enum EReact : int32 { ReactFront, ReactBack, ReactLeft, ReactRight };   // the side the blow came from
	const TCHAR* ActionSource();
	int32 NumAttacks();
	float AttackLength(int32 I);
	float AttackHit(int32 I);                         // 0..1: when the blow lands (the striking hand's fastest moment)
	void SampleAttack(int32 I, double T, TArray<FTransform>& Out);
	bool HasReacts();
	float ReactLength(int32 Dir);
	void SampleReact(int32 Dir, double T, TArray<FTransform>& Out);
	int32 NumDeaths();                                // only the ones that end low on the floor
	float DeathLength(int32 I);
	int32 DeathFall(int32 I);                         // +1 falls forward, -1 backward, 0 slumps where it stands
	void SampleDeath(int32 I, double T, TArray<FTransform>& Out);   // T past the end holds the last frame
	const TArray<float>& UpperBodyMask();
	// Largest angle (degrees) between a bone of the source's reference idle carried over and the same bone
	// of this skeleton's idle: 0 when the transfer is right (the smoke test checks it).
	double RetargetIdleError();
	// The body's physics asset for ragdolls (the mesh's own, else the pack's by path), or null.
	class UPhysicsAsset* PhysicsAsset();
}

namespace KfWraith
{
	using FData = KfAnim::FData;
	enum EClip : int32
	{
		Idle, JogF, JogB, JogL, JogR,                 // combat: rifle up
		RelaxIdle, RelaxJogF, RelaxJogB, RelaxJogL, RelaxJogR,
		JumpStart, JumpApex, JumpLand,                // sword / unarmed
		JumpStartC, JumpApexC, JumpLandC,             // rifle up
		HitFront, HitBack, HitLeft, HitRight,         // the side the blow came from
		DeathForward, DeathBackward,
		ClipCount
	};
	// Jump_Start begins with a crouch before take-off; the character leaves the ground at once, so it
	// plays from here (seconds: its lowest pelvis).
	float TakeOff(int32 StartClip);

	// Sword strikes: the melee minion's attacks carried onto Wraith, measured once on his skeleton.
	struct FSwing
	{
		int32 Clip = 0;                               // KfMinion clip
		float Start = 0, End = 0;                     // the part that plays (seconds)
		float Hit = 0.5f;                             // 0..1 through that part: the right hand's fastest moment
		FVector2D Dir = FVector2D(1, 0);              // the strike's travel in the actor's frame: (right, up), unit
	};
	const TArray<FSwing>& Swings();                   // empty without the minions pack
	int32 PickSwing(const FVector2D& Dir);            // the strike whose travel is closest to Dir, or -1
	void SampleSwing(int32 Swing, double T, TArray<FTransform>& Out);   // T in seconds of the clip
	const TArray<float>& UpperBodyMask();
	// The strikes' mask: the upper body, the free left arm only a third (the minion fights with two blades).
	const TArray<float>& SwingMask();
	const FData& Get();
	inline void Sample(int32 Clip, double Time, TArray<FTransform>& Out) { KfAnim::Sample(Get(), Clip, Time, Out); }

	// The rifle's muzzle (Muzzle_01 socket): the bone it rides on, and its offset and barrel axis in
	// that bone's space.
	struct FMuzzle { int32 Bone = -1; FVector3d Offset = FVector3d::ZeroVector; FVector3d Axis = FVector3d(1, 0, 0); };
	const FMuzzle& Muzzle();
	int32 GunSlot();                                  // material slot of the rifle
}
