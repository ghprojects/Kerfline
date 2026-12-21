// Kerf Slicer - tiny game-thread profiler for the stress run (-ExecCmds="KfStress").
// Scopes add their wall time to a per-section total; the game mode turns the totals into
// milliseconds per frame for each phase of the run. Cost when nobody reads it: two clock reads.
#pragma once

#include "CoreMinimal.h"
#include "HAL/PlatformTime.h"

namespace KfProf
{
	enum ESection : int32
	{
		PlayerTick,      // whole player tick (input, weapons, animation, skinning, attach)
		AimPoint,        //   of which: finding the aim point (ray vs every sliceable)
		FireCutter,      //   of which: firing the cutter (25 rays vs every sliceable, queue cuts)
		HollowAI,        // enemy think + animate (bones only)
		Skin,            // CPU skinning, player + enemies
		Upload,          // mesh upload to the procedural mesh component, player + enemies
		ClusterBounds,   // ray tests against skinned bodies
		DebrisTick,      // debris actor ticks
		Commit,          // turning finished cuts into meshes and physics bodies
		SpawnPiece,      //   of which: spawning a debris piece (mesh + physics)
		Collision,       //     of which: its convex collision and physics setup
		AnchorRebuild,   //   of which: rebuilding a wounded body
		DieBake,         //   of which: baking a dead body into one rigid piece (hull + mass)
		Count
	};

	KERFSLICER_API extern double GMs[Count];
	KERFSLICER_API extern int32 GCalls[Count];
	KERFSLICER_API extern double GMax[Count];   // longest single call
	KERFSLICER_API const TCHAR* Name(int32 Section);
	inline void Reset() { for (int32 i = 0; i < Count; ++i) { GMs[i] = 0; GCalls[i] = 0; GMax[i] = 0; } }

	struct FScope
	{
		int32 S; double T0;
		explicit FScope(int32 In) : S(In), T0(FPlatformTime::Seconds()) {}
		~FScope() { const double Ms = (FPlatformTime::Seconds() - T0) * 1000.0; GMs[S] += Ms; ++GCalls[S]; if (Ms > GMax[S]) GMax[S] = Ms; }
	};
}

#define KF_PROF_CAT2(A, B) A##B
#define KF_PROF_CAT(A, B) KF_PROF_CAT2(A, B)
#define KF_PROF(Section) KfProf::FScope KF_PROF_CAT(KfProfScope_, __LINE__)(KfProf::Section)
