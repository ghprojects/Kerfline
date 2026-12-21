// Kerfline - HUD: reticle with the cutter's fan orientation, health, wave, slicing stats, help.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "KfHUD.generated.h"

UCLASS()
class KERFLINE_API AKfHUD : public AHUD
{
	GENERATED_BODY()
public:
	virtual void DrawHUD() override;
private:
	void Text(const FString& S, float X, float Y, const FLinearColor& C, float Scale = 1.f);
	double FpsFrames = 0, FpsTime = 0, FpsShown = 0, MsShown = 0; // counter, refreshed twice a second
};
