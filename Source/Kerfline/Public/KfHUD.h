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
	// filled shapes (translucent triangles, flushed in one draw)
	void Quad(const FVector2D& A, const FVector2D& B, const FVector2D& C, const FVector2D& D, const FLinearColor& Col, const FLinearColor* ColCD = nullptr);
	void FlushShapes();
	TArray<struct FCanvasUVTri> Shapes;
	// the player's health bar: Front follows the health (eased), Trail holds the old value for a moment
	// after a hit and then drains, so the chunk a blow took stays visible
	void DrawHealthBar(const class AKfPlayer* P, float X, float Y, float Scale, float Dt);
	void DrawDamageEdges(const class AKfPlayer* P, float Dt);
	// the weapon panel, mirroring the health bar at the bottom right: icon, name and mode, magazine
	// count and reserve, a pip per round, reload progress; the grab's hint as a chip above it
	void DrawWeaponPanel(class AKfPlayer* P, float Right, float Y, float Scale);
	float TextWidth(const FString& S, float Scale) const;
	float AmmoShown = -1.f;
	// the jetpack's tank: a thin bar over the health panel, shown while it is not full
	void DrawJetGauge(const class AKfPlayer* P, float X, float Y, float Scale, float Dt);
	float JetShown = 0.f;
	int32 LastWeapon = -1;   // eases down as rounds go, so a burst reads as a sweep
	float Front = -1.f, Trail = -1.f, TrailHold = 0.f, LastHealth = -1.f, Pulse = 0.f, EdgeLow = 0.f;
public:
	UFUNCTION(Exec) void KfHudDemo();     // dev: walks the bar through full / hit / low / refilling, with screenshots
private:
	float DemoT = -1.f;
	int32 DemoStep = 0;
	double FpsFrames = 0, FpsTime = 0, FpsShown = 0, MsShown = 0; // counter, refreshed twice a second
};
