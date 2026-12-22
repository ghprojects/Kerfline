// Kerf Combat - small interface sounds made in code (no sound assets needed): the weapon wheel's tick
// and its pick chime. Your own Sound assets replace them wherever a component offers a sound slot.
#pragma once

#include "CoreMinimal.h"

class UObject;

enum class EKfUISound : uint8
{
	Tick,     // a short bright click: the pointer moves onto another slice
	Pick,     // a quick rising two-note chime: a weapon is taken
	Rewind,   // a swelling, rising sweep: something is being pulled back in time
	Fuse,     // a soft low knock with a bright edge: pieces snap back together
};

namespace KfUISound
{
	constexpr int32 SampleRate = 48000;
	/** The sound's samples (mono, 16 bit, SampleRate). Variant shifts the pitch a little (e.g. the slice index). */
	KERFCOMBAT_API TArray<int16> Render(EKfUISound Sound, int32 Variant = 0);
	/** Play it for the local player (2D, at normal pitch even while the game is slowed). */
	KERFCOMBAT_API void Play(const UObject* WorldContext, EKfUISound Sound, float Volume = 1.f, int32 Variant = 0);
}
