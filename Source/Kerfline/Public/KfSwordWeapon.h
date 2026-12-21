// Kerfline - the demo's sword as a Kerf Slicer weapon: the weapon manager equips it in slot 2 and
// sends it the fire and aim buttons; the player plays the swing (its blade plane cuts what it meets).
#pragma once

#include "CoreMinimal.h"
#include "KfWeaponComponent.h"
#include "KfSwordWeapon.generated.h"

UCLASS(ClassGroup = (Kerfline), meta = (BlueprintSpawnableComponent))
class KERFLINE_API UKfSwordWeapon : public UKfWeaponComponent
{
	GENERATED_BODY()
public:
	UKfSwordWeapon();
	virtual void OnFirePressed_Implementation() override;          // slash along the mouse motion
	virtual void OnAimChanged_Implementation(bool bAim) override;  // right mouse: overhead strike
	virtual void DrawWheelGlyph(UCanvas* Canvas, const FVector2D& Center, float Size, const FLinearColor& Color) const override;
};
