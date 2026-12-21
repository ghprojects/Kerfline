// Kerf Combat - weapon base: ammo, reload, muzzle.
#include "KfWeaponComponent.h"
#include "KfView.h"
#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/Texture2D.h"
#include "TextureResource.h"

UKfWeaponComponent::UKfWeaponComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	bAutoActivate = true;
}

void UKfWeaponComponent::BeginPlay()
{
	Super::BeginPlay();
	Ammo = MagazineSize;
	Reserve = StartingReserve < 0 ? MaxReserve : FMath::Min(StartingReserve, MaxReserve);
}

void UKfWeaponComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UWorld* W = GetWorld()) W->GetTimerManager().ClearTimer(ReloadTimer);
	Super::EndPlay(Reason);
}

FText UKfWeaponComponent::GetDisplayName() const
{
	return DisplayName.IsEmpty() ? FText::FromString(GetName()) : DisplayName;
}

// ------------------------------------------------------------------- wheel icon
void UKfWeaponComponent::DrawWheelIcon(UCanvas* Canvas, const FVector2D& Center, float Size, const FLinearColor& Color) const
{
	if (!Canvas) return;
	if (WheelIcon && WheelIcon->GetResource())
	{
		const float Aspect = WheelIcon->GetSizeY() > 0 ? float(WheelIcon->GetSizeX()) / WheelIcon->GetSizeY() : 1.f;
		const FVector2D Sz = Aspect >= 1.f ? FVector2D(Size, Size / Aspect) : FVector2D(Size * Aspect, Size);
		FCanvasTileItem T(Center - Sz * 0.5, WheelIcon->GetResource(), Sz, Color);
		T.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(T);
		return;
	}
	DrawWheelGlyph(Canvas, Center, Size, Color);
}

void UKfWeaponComponent::DrawWheelGlyph(UCanvas* Canvas, const FVector2D& Center, float Size, const FLinearColor& Color) const
{
	UFont* Font = GEngine ? GEngine->GetLargeFont() : nullptr;
	if (!Font) return;
	const FString S = FString::FromInt(Slot);
	float W = 0, H = 0;
	Canvas->StrLen(Font, S, W, H);
	const float K = FMath::Max(1.f, Size / FMath::Max(H, 1.f) * 0.6f);
	FCanvasTextItem T(Center - FVector2D(W, H) * K * 0.5f, FText::FromString(S), Font, Color);
	T.Scale = FVector2D(K, K);
	Canvas->DrawItem(T);
}

void UKfWeaponComponent::DrawGlyphLines(UCanvas* Canvas, const FVector2D& Center, float Size, TConstArrayView<FVector2D> Points, const FLinearColor& Color, bool bClosed, float Degrees)
{
	if (!Canvas || Points.Num() < 2) return;
	const float H = Size * 0.5f, C = FMath::Cos(FMath::DegreesToRadians(Degrees)), Sn = FMath::Sin(FMath::DegreesToRadians(Degrees));
	auto Map = [&](const FVector2D& P) { return Center + FVector2D(P.X * C - P.Y * Sn, P.X * Sn + P.Y * C) * H; };
	const float Thick = FMath::Max(1.5f, Size / 34.f);
	const int32 N = Points.Num();
	for (int32 i = 0; i < (bClosed ? N : N - 1); ++i)
	{
		FCanvasLineItem L(Map(Points[i]), Map(Points[(i + 1) % N]));
		L.SetColor(Color);
		L.LineThickness = Thick;
		Canvas->DrawItem(L);
	}
}

// ------------------------------------------------------------------- ammo
float UKfWeaponComponent::GetReloadProgress() const
{
	if (!bReloading || !GetWorld()) return 0.f;
	return ReloadTime > 0 ? FMath::Clamp(float((GetWorld()->GetTimeSeconds() - ReloadStart) / ReloadTime), 0.f, 1.f) : 1.f;
}

bool UKfWeaponComponent::HasAmmoForShot() const
{
	return !bUsesAmmo || (!bReloading && Ammo >= AmmoPerShot);
}

bool UKfWeaponComponent::ConsumeAmmo()
{
	if (!bUsesAmmo) return true;
	if (bReloading) return false;
	if (Ammo < AmmoPerShot)
	{
		OnEmpty.Broadcast();
		if (EmptySound) UGameplayStatics::PlaySoundAtLocation(this, EmptySound, GetMuzzleLocation());
		if (bAutoReload) StartReload();
		return false;
	}
	Ammo -= AmmoPerShot;
	AmmoChanged();
	if (Ammo < AmmoPerShot && bAutoReload) StartReload(); // the last round: straight into a reload
	return true;
}

bool UKfWeaponComponent::StartReload()
{
	if (!bUsesAmmo || bReloading || Ammo >= MagazineSize || (!bInfiniteReserve && Reserve <= 0) || !GetWorld()) return false;
	bReloading = true;
	ReloadStart = GetWorld()->GetTimeSeconds();
	if (ReloadSound) UGameplayStatics::PlaySoundAtLocation(this, ReloadSound, GetMuzzleLocation());
	OnReloadStarted.Broadcast();
	if (ReloadTime > 0) GetWorld()->GetTimerManager().SetTimer(ReloadTimer, this, &UKfWeaponComponent::FinishReload, ReloadTime, false);
	else FinishReload();
	return true;
}

void UKfWeaponComponent::FinishReload()
{
	if (!bReloading) return;
	bReloading = false;
	const int32 Want = MagazineSize - Ammo;
	const int32 Take = bInfiniteReserve ? Want : FMath::Min(Want, Reserve);
	Ammo += Take;
	if (!bInfiniteReserve) Reserve -= Take;
	AmmoChanged();
	OnReloadFinished.Broadcast();
}

void UKfWeaponComponent::CancelReload()
{
	if (!bReloading) return;
	bReloading = false;
	if (UWorld* W = GetWorld()) W->GetTimerManager().ClearTimer(ReloadTimer);
}

void UKfWeaponComponent::AddAmmo(int32 Rounds)
{
	Reserve = FMath::Clamp(Reserve + Rounds, 0, MaxReserve);
	AmmoChanged();
}

void UKfWeaponComponent::RefillAmmo()
{
	CancelReload();
	Ammo = MagazineSize;
	Reserve = MaxReserve;
	AmmoChanged();
}

void UKfWeaponComponent::SetAmmo(int32 InMagazine, int32 InReserve)
{
	CancelReload();
	Ammo = FMath::Clamp(InMagazine, 0, MagazineSize);
	Reserve = FMath::Clamp(InReserve, 0, MaxReserve);
	AmmoChanged();
}

void UKfWeaponComponent::DrawAmmo(UCanvas* Canvas, FLinearColor Color) const
{
	if (!Canvas || !bUsesAmmo || !bDrawAmmo) return;
	const float Cx = Canvas->ClipX * 0.5f, Cy = Canvas->ClipY * 0.5f;
	UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
	const bool bLow = Ammo < FMath::Max(AmmoPerShot, MagazineSize / 4);
	const FLinearColor C = bReloading ? FLinearColor(1.f, 0.8f, 0.3f) : (bLow ? FLinearColor(1.f, 0.45f, 0.3f) : Color);
	const FString Text = bReloading ? FString(TEXT("RELOAD"))
		: (bInfiniteReserve ? FString::Printf(TEXT("%d"), Ammo) : FString::Printf(TEXT("%d | %d"), Ammo, Reserve));
	FCanvasTextItem T(FVector2D(Cx + 70.f, Cy + 34.f), FText::FromString(Text), Font, C);
	T.EnableShadow(FLinearColor::Black);
	Canvas->DrawItem(T);
	if (!bReloading) return;
	// the reload fills a ring round the crosshair
	const float P = GetReloadProgress(), R = 26.f;
	const int32 Seg = 40, Lit = FMath::RoundToInt(Seg * P);
	for (int32 i = 0; i < Lit; ++i)
	{
		const float A0 = -HALF_PI + 2.f * PI * i / Seg, A1 = -HALF_PI + 2.f * PI * (i + 1) / Seg;
		FCanvasLineItem L(FVector2D(Cx + R * FMath::Cos(A0), Cy + R * FMath::Sin(A0)), FVector2D(Cx + R * FMath::Cos(A1), Cy + R * FMath::Sin(A1)));
		L.SetColor(C);
		L.LineThickness = 2.f;
		Canvas->DrawItem(L);
	}
}

// ------------------------------------------------------------------- muzzle
FVector UKfWeaponComponent::GetMuzzleLocation() const
{
	if (MuzzleProvider) return MuzzleProvider();
	if (MuzzleComponent) return MuzzleSocket.IsNone() ? MuzzleComponent->GetComponentLocation() : MuzzleComponent->GetSocketLocation(MuzzleSocket);
	const KfView::FView V = KfView::Get(GetOwner());
	const FRotationMatrix M(V.Rotation);
	return V.Location + M.GetUnitAxis(EAxis::X) * 60.0 - M.GetUnitAxis(EAxis::Z) * 20.0;
}

// ------------------------------------------------------------------- manager events
void UKfWeaponComponent::OnEquipped_Implementation() { Activate(true); }
void UKfWeaponComponent::OnUnequipped_Implementation() { CancelReload(); Deactivate(); }
void UKfWeaponComponent::OnFirePressed_Implementation() {}
void UKfWeaponComponent::OnFireReleased_Implementation() {}
void UKfWeaponComponent::OnAimChanged_Implementation(bool) {}
void UKfWeaponComponent::OnAltMode_Implementation() {}
void UKfWeaponComponent::OnReload_Implementation() { StartReload(); }
bool UKfWeaponComponent::OnWheelWhileAiming_Implementation(int32) { return false; }
