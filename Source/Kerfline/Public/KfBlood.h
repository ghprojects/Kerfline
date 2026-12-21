// Kerfline - blood on the ground, from the Vefects free blood pack when the project has it
// (Content/Vefects/VFX_Free_Blood; without it, or with -KfNoBlood, every call does nothing).
//
// Nothing splashes in the air or on the bodies: a wound only marks the floor. The pack's splats are
// flat, made to lie on a surface, so each one is laid on the ground (found by a trace) where the blood
// would land: thrown on along the blow, dripping under a cut, a trail of drops behind a stump. Splats
// are pooled and capped, so full-auto fire into a crowd stays cheap.
//
// The pack's shaders are warmed when the level starts (Prewarm), so the first wound doesn't hitch
// or show nothing while they compile.
#pragma once

#include "CoreMinimal.h"

class AActor;

namespace KfBlood
{
	bool IsAvailable();
	// struck at Point by a blow travelling along Dir; Strength 0..1 (a bullet ~0.4, a heavy blow 1)
	void Hit(const UObject* WorldContext, const FVector& Point, const FVector& Dir, float Strength, const AActor* Victim = nullptr);
	// cut through flesh at Point (plane normal N): a pool under the cut, thrown to both sides
	void Cut(const UObject* WorldContext, const FVector& Point, const FVector& N, float Strength, const AActor* Victim = nullptr);
	// one beat of a bleeding stump, spraying along Dir: a drop on the floor
	void Spurt(const UObject* WorldContext, const FVector& Point, const FVector& Dir, float Strength, const AActor* Victim = nullptr);

	// Warms every blood system: finishes its shaders (editor builds compile them on first use) and
	// draws each once, too small to see, at At (put it in view, so its render states are made now).
	// Returns how many systems were warmed.
	int32 Prewarm(const UObject* WorldContext, const FVector& At);
	bool IsWarm();
	// lays the stains queued since the last frame, a few a frame (the game mode calls it every tick)
	void Tick();

	// pieces of a body (severed limbs, the stiffened dead) carry this tag: shooting or cutting them bleeds too
	extern const FName FleshTag;

	// counters (the smoke test): stains asked for, stains showing
	int32 SplatCount();
	int32 LiveCount();
	FString CostReport(bool bReset);   // time spent in blood code since the last reset
}
