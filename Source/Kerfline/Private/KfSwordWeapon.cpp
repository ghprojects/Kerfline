// Kerfline - sword weapon.
#include "KfSwordWeapon.h"
#include "KfPlayer.h"

UKfSwordWeapon::UKfSwordWeapon()
{
	DisplayName = NSLOCTEXT("Kerfline", "Sword", "Sword");
	PrimaryComponentTick.bCanEverTick = false;
}

void UKfSwordWeapon::OnFirePressed_Implementation()
{
	if (AKfPlayer* P = Cast<AKfPlayer>(GetOwner())) P->StartSwing(false);
}

void UKfSwordWeapon::OnAimChanged_Implementation(bool bAim)
{
	if (AKfPlayer* P = Cast<AKfPlayer>(GetOwner()); P && bAim) P->StartSwing(true);
}

void UKfSwordWeapon::DrawWheelGlyph(UCanvas* Canvas, const FVector2D& Center, float Size, const FLinearColor& Color) const
{
	// a straight sword, tip up and to the right
	const FVector2D Blade[] = { {-0.08, 0.34}, {-0.08, -0.78}, {0.0, -1.0}, {0.08, -0.78}, {0.08, 0.34} };
	const FVector2D Fuller[] = { {0.0, 0.25}, {0.0, -0.7} };
	const FVector2D Guard[] = { {-0.38, 0.34}, {0.38, 0.34}, {0.38, 0.44}, {-0.38, 0.44} };
	const FVector2D Grip[] = { {-0.055, 0.44}, {-0.055, 0.8}, {0.055, 0.8}, {0.055, 0.44} };
	const FVector2D Pommel[] = { {-0.1, 0.8}, {0.1, 0.8}, {0.1, 0.94}, {-0.1, 0.94} };
	DrawGlyphLines(Canvas, Center, Size, Blade, Color, false, 45.f);
	DrawGlyphLines(Canvas, Center, Size, Fuller, Color * FLinearColor(1, 1, 1, 0.6f), false, 45.f);
	DrawGlyphLines(Canvas, Center, Size, Guard, Color, true, 45.f);
	DrawGlyphLines(Canvas, Center, Size, Grip, Color, false, 45.f);
	DrawGlyphLines(Canvas, Center, Size, Pommel, Color, true, 45.f);
}
