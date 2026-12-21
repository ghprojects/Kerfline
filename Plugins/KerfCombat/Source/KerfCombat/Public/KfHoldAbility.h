// Kerf Combat - a "hold" ability the weapon manager can drive: hold a key to pick something up, the fire
// button throws it, letting go drops it. Implement it on any actor component (Kerf Slicer's Kf Grab does)
// and the Kf Weapon Manager on the same actor finds it.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "KfHoldAbility.generated.h"

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UKfHoldAbility : public UInterface
{
	GENERATED_BODY()
};

class KERFCOMBAT_API IKfHoldAbility
{
	GENERATED_BODY()
public:
	/** The hold key went down: pick up what is aimed at. */
	virtual void HoldStart() = 0;
	/** The hold key came up: drop what is held. */
	virtual void HoldEnd() = 0;
	/** Fire while holding: throw it. Return false if nothing was thrown (the click then goes to the weapon). */
	virtual bool HoldThrow() = 0;
	virtual bool IsHoldingSomething() const = 0;
	/** The manager now reads the input: stop reading your own keys. */
	virtual void OnManagedByWeapons() {}
};
