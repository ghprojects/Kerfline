// Kerf Comic - a comic-book look as a post-process: ink outlines and cel shading.
//
// Turn it on with the console variable r.KerfComic 1 (or UKfComicLibrary::SetComicEnabled). It draws on
// game views only (r.KerfComic.Editor 1 adds editor viewports). Everything is tuned with console
// variables, which also work from DefaultEngine.ini [SystemSettings]:
//   r.KerfComic.Outline          ink line width in pixels at 1080p (default 1.5; 0: no ink)
//   r.KerfComic.OutlineThreshold how sharp a crease must be to get a line (default 0.5; lower: more lines)
//   r.KerfComic.InkFade          distance (m) at which lines have faded to r.KerfComic.InkFar (default 60)
//   r.KerfComic.InkFar           line strength far away, 0..1 (default 0.35)
//   r.KerfComic.Bands            light bands of the cel shading (default 4; 0: no cel shading)
//   r.KerfComic.BandSoftness     0 hard edges .. 0.5 smooth (default 0.08)
//   r.KerfComic.CelStrength      0..1, how far the light is flattened into the bands (default 0.85)
//   r.KerfComic.Saturation       colour boost (default 1.15)
// It works on the deferred renderer (desktop and console); the lines come from the depth buffer, so they
// need no material changes and work with Substrate too. The HUD draws on top, untouched.
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "KfComic.generated.h"

UCLASS()
class KERFCOMIC_API UKfComicLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	/** Turn the comic look on or off (r.KerfComic). */
	UFUNCTION(BlueprintCallable, Category = "Kerf Comic") static void SetComicEnabled(bool bEnabled);
	UFUNCTION(BlueprintPure, Category = "Kerf Comic") static bool IsComicEnabled();
	/** Flip it; returns whether it is now on. */
	UFUNCTION(BlueprintCallable, Category = "Kerf Comic") static bool ToggleComic();
};
