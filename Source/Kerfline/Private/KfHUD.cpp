// Kerfline - HUD drawing (Canvas only, no widget assets).
#include "KfHUD.h"
#include "KfManny.h"
#include "KfGameMode.h"
#include "KfPlayer.h"
#include "KfHollow.h"
#include "Misc/App.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Kismet/GameplayStatics.h"

void AKfHUD::Text(const FString& S, float X, float Y, const FLinearColor& C, float Scale)
{
	if (!Canvas || !GEngine) return;
	Canvas->SetDrawColor(C.ToFColor(true));
	Canvas->DrawText(GEngine->GetMediumFont(), S, X, Y, Scale, Scale);
}

void AKfHUD::DrawHUD()
{
	Super::DrawHUD();
	if (!Canvas) return;
	AKfPlayer* P = Cast<AKfPlayer>(UGameplayStatics::GetPlayerPawn(this, 0));
	AKfGameMode* GM = AKfGameMode::Get(this);
	const float W = Canvas->ClipX, H = Canvas->ClipY, Cx = W * 0.5f, Cy = H * 0.5f;
	const FLinearColor Teal(0.3f, 1.f, 0.9f), Amber(1.f, 0.7f, 0.2f), Dim(0.75f, 0.8f, 0.85f), Red(1.f, 0.25f, 0.2f);

	// FPS counter (top centre): frames averaged over half a second, in real time
	FpsFrames += 1; FpsTime += FApp::GetDeltaTime();
	if (FpsTime >= 0.5) { FpsShown = FpsFrames / FpsTime; MsShown = 1000.0 * FpsTime / FpsFrames; FpsFrames = 0; FpsTime = 0; }
	{
		const FLinearColor Fc = FpsShown >= 55 ? Teal : (FpsShown >= 30 ? Amber : Red);
		DrawRect(FLinearColor(0, 0, 0, 0.55f), Cx - 64, 8, 128, 24); // readable over the bright ceiling
		Text(FString::Printf(TEXT("FPS %d   %.1f ms"), FMath::RoundToInt(FpsShown), MsShown), Cx - 55, 12, Fc);
	}

	if (P)
	{
		// reticle: the cutter's cut line and the grab's ring are drawn by the Kerf Slicer components
		// themselves (bDrawReticle); the sword shows a small diamond
		if (P->Weapon == EKfWeapon::Sword)
		{
			DrawLine(Cx - 7, Cy, Cx, Cy - 7, Dim, 1.5f); DrawLine(Cx, Cy - 7, Cx + 7, Cy, Dim, 1.5f);
			DrawLine(Cx + 7, Cy, Cx, Cy + 7, Dim, 1.5f); DrawLine(Cx, Cy + 7, Cx - 7, Cy, Dim, 1.5f);
		}
		// health
		const float Bw = 260.f, Bx = 30.f, By = H - 60.f;
		DrawRect(FLinearColor(0, 0, 0, 0.5f), Bx - 3, By - 3, Bw + 6, 22);
		DrawRect(FMath::Lerp(Red, Teal, P->GetHealth() / 100.f), Bx, By, Bw * P->GetHealth() / 100.f, 16);
		Text(FString::Printf(TEXT("INTEGRITY %d"), FMath::RoundToInt(P->GetHealth())), Bx, By - 26, Dim);
		FString Tool;
		auto AmmoText = [](const UKfWeaponComponent* W)
		{
			return W->IsReloading() ? FString::Printf(TEXT("RELOADING %d%%"), FMath::RoundToInt(W->GetReloadProgress() * 100.f))
				: FString::Printf(TEXT("%d / %d"), W->GetAmmo(), W->GetReserve());
		};
		if (P->Weapon == EKfWeapon::Cutter)
			Tool = FString::Printf(TEXT("KERF CUTTER  %s   cut angle %d deg%s"), *AmmoText(P->Cutter), FMath::RoundToInt(P->Cutter->GetCutAngle()), P->Cutter->IsSpinning() ? TEXT("   spinning - release to fire") : TEXT(""));
		else if (P->Weapon == EKfWeapon::Rifle)
			Tool = FString::Printf(TEXT("ASSAULT RIFLE  %s   %s"), *AmmoText(P->Rifle), P->Rifle->IsFullAuto() ? TEXT("AUTO") : TEXT("SINGLE"));
		else
			Tool = TEXT("SWORD  (slash follows the mouse)");
		if (P->Grabber->IsHolding()) Tool += TEXT("    GRAB: holding - LMB throw, release E drop");
		else if (P->Grabber->GetTarget()) Tool += TEXT("    E: grab");
		Text(Tool, Bx + Bw + 30, By - 4, Amber);
		if (!P->LastAction.IsEmpty()) Text(P->LastAction, Bx + Bw + 30, By - 30, Dim, 0.9f);
		if (P->HurtFlash > 0) DrawRect(FLinearColor(0.6f, 0.f, 0.f, 0.35f * P->HurtFlash), 0, 0, W, H);
		if (P->IsDead())
		{
			DrawRect(FLinearColor(0, 0, 0, 0.55f), 0, 0, W, H);
			Text(TEXT("OVERRUN"), Cx - 70, Cy - 40, Red, 2.f);
			Text(TEXT("Enter: restart    Esc: quit"), Cx - 120, Cy + 10, Dim);
		}
		if (P->bShowHelp)
		{
			const TCHAR* Lines[] = {
				TEXT("WASD move   Shift sprint   Space jump   Mouse look"),
				TEXT("1 gun (1 again or B: Kerf Cutter / assault rifle)   2 Sword   wheel / Q switch   hold Tab: weapon wheel (mouse picks)   V melee"),
				TEXT("LMB fire   RMB aim   R reload   Cutter aiming: hold LMB to spin the cut, release to fire; wheel turns it"),
				TEXT("MMB: cutter flips the cut 90 deg, rifle auto / single   Sword: LMB slash along the mouse, RMB overhead"),
				TEXT("Hold E: grab what is under the crosshair, LMB throws it, F hurls it to pin it with lightning (10 s), release E to drop"),
				TEXT("F1 cut-loop overlay   H hide help   Esc quit"),
			};
			float Y = 20.f;
			for (const TCHAR* L : Lines) { Text(L, 30, Y, Dim, 0.85f); Y += 20.f; }
		}
	}
	if (!KfManny::Get().bValid)
	{
		// a fresh clone of the repository: say what to add for the Hollows
		Text(TEXT("Manny (UE5 Mannequins) not found: no Hollows will come."), Cx - 260, 150, Amber);
		Text(TEXT("Copy the engine's Templates/TemplateResources/High/Characters/Content/Mannequins to Content/Characters/Mannequins (see THIRD_PARTY_NOTICES.md)."), Cx - 520, 174, Dim, 0.85f);
	}
	if (GM)
	{
		Text(FString::Printf(TEXT("WAVE %d    KILLS %d    LIMBS %d"), GM->Wave, GM->Kills, GM->Severed), W - 360, 20, Amber);
		// a life bar over every hurt (or crawling) Hollow
		APlayerController* PC = GetOwningPlayerController();
		for (const TWeakObjectPtr<AActor>& Wk : GM->GetSliceables())
		{
			const AKfHollow* Ho = Cast<AKfHollow>(Wk.Get());
			if (!Ho || Ho->IsDead() || !PC || (Ho->GetHealth() >= AKfHollow::MaxHealth && !Ho->IsCrawling())) continue;
			FVector2D S;
			if (!PC->ProjectWorldLocationToScreen(Ho->HeadWorld() + FVector(0, 0, 32.0), S)) continue;
			const float Frac = Ho->GetHealth() / AKfHollow::MaxHealth, Bw2 = 56.f;
			DrawRect(FLinearColor(0, 0, 0, 0.6f), S.X - Bw2 / 2 - 1, S.Y - 1, Bw2 + 2, 7);
			DrawRect(FMath::Lerp(Red, Amber, Frac), S.X - Bw2 / 2, S.Y, Bw2 * Frac, 5);
		}
		const FKfSliceStats& S = GM->Stats();
		Text(FString::Printf(TEXT("cuts %d  last: %s"), S.Cuts, *S.LastTarget), W - 360, 50, Dim, 0.8f);
		Text(FString::Printf(TEXT("slice %.2f ms (worker)  latency %.1f ms  commit %.2f ms"), S.LastSliceMs, S.LastLatencyMs, S.LastCommitMs), W - 360, 68, Dim, 0.8f);
		Text(FString::Printf(TEXT("tris %d -> %d  pieces %d  loops %d  holes %d  repaired %d"), S.LastTrisIn, S.LastTrisOut, S.LastFragments, S.LastLoops, S.LastHoles, S.LastRepaired), W - 360, 86, Dim, 0.8f);
		Text(FString::Printf(TEXT("pending %d  debris %d"), S.Pending, S.Pieces), W - 360, 104, Dim, 0.8f);
		if (GM->WaveBanner > 0) Text(FString::Printf(TEXT("WAVE %d"), GM->Wave), Cx - 60, H * 0.25f, FLinearColor(1, 0.6f, 0.2f, FMath::Min(1.f, GM->WaveBanner)), 2.f);
	}
}
