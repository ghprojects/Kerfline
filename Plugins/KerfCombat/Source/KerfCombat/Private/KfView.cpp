// Kerf Combat - aiming view.
#include "KfView.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/HUD.h"
#include "GameFramework/Pawn.h"
#include "Engine/Canvas.h"
#include "UObject/UnrealType.h"
#include "GameFramework/PlayerController.h"

APlayerController* KfView::LocalPlayer(const AActor* Owner)
{
	for (const AActor* A = Owner; A; A = A->GetOwner())
		if (const APawn* P = Cast<APawn>(A))
			if (APlayerController* PC = Cast<APlayerController>(P->GetController()))
				return PC->IsLocalController() ? PC : nullptr;
	return nullptr;
}

KfView::FView KfView::Get(const AActor* Owner)
{
	FView V;
	if (!Owner) return V;
	V.PC = LocalPlayer(Owner);
	if (V.PC && V.PC->PlayerCameraManager)
	{
		V.Location = V.PC->PlayerCameraManager->GetCameraLocation();
		V.Rotation = V.PC->PlayerCameraManager->GetCameraRotation();
		V.Fov = V.PC->PlayerCameraManager->GetFOVAngle();
		return V;
	}
	Owner->GetActorEyesViewPoint(V.Location, V.Rotation);
	return V;
}

UCanvas* KfView::HudCanvas(AHUD* HUD, UCanvas* Fallback)
{
	// AHUD::Canvas is protected; it is a reflected property, so read it through reflection
	static const FObjectPropertyBase* Prop = FindFProperty<FObjectPropertyBase>(AHUD::StaticClass(), TEXT("Canvas"));
	UCanvas* C = HUD && Prop ? Cast<UCanvas>(Prop->GetObjectPropertyValue_InContainer(HUD)) : nullptr;
	return C ? C : Fallback;
}
