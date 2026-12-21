// Kerf Combat - the view a tool aims with: the owning player's camera (exactly what was rendered), or
// for an AI owner its eyes.
#pragma once

#include "CoreMinimal.h"

class AActor;
class APlayerController;
class AHUD;
class UCanvas;

namespace KfView
{
	struct FView
	{
		FVector Location = FVector::ZeroVector;
		FRotator Rotation = FRotator::ZeroRotator;
		float Fov = 90.f;
		APlayerController* PC = nullptr;   // the local player controller, when there is one
		FVector Forward() const { return Rotation.Vector(); }
	};
	KERFCOMBAT_API FView Get(const AActor* Owner);
	// The controller of Owner (or of the pawn that owns it) if it is a local player.
	KERFCOMBAT_API APlayerController* LocalPlayer(const AActor* Owner);
	// The HUD's own canvas while it draws (AHUD::OnHUDPostRender hands over the debug canvas, which
	// is drawn in a separate pass and left out of screenshots), or Fallback.
	KERFCOMBAT_API UCanvas* HudCanvas(AHUD* HUD, UCanvas* Fallback);
}
