// Kerfline - HUD drawing (Canvas only, no widget assets).
#include "KfHUD.h"
#include "KfManny.h"
#include "KfGameMode.h"
#include "KfPlayer.h"
#include "KfSwordWeapon.h"
#include "KfCutterComponent.h"
#include "KfRifleComponent.h"
#include "KfGrabComponent.h"
#include "KfHollow.h"
#include "Misc/App.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Kismet/GameplayStatics.h"
#include "KfHealthComponent.h"
#include "CanvasItem.h"
#include "GlobalRenderResources.h"
#include "UnrealClient.h"
#include "Misc/CommandLine.h"

void AKfHUD::Text(const FString& S, float X, float Y, const FLinearColor& C, float Scale)
{
	if (!Canvas || !GEngine) return;
	Canvas->SetDrawColor(C.ToFColor(true));
	Canvas->DrawText(GEngine->GetMediumFont(), S, X, Y, Scale, Scale);
}

void AKfHUD::Quad(const FVector2D& A, const FVector2D& B, const FVector2D& C, const FVector2D& D, const FLinearColor& Col, const FLinearColor* ColCD)
{
	// A B on one edge, D C on the other (A-B-C-D round the outline); ColCD colours C and D (a gradient).
	// Colours are given as seen on screen (like the text's); the triangles take linear ones.
	auto Lin = [](const FLinearColor& C) { return FLinearColor(FMath::Pow(C.R, 2.2f), FMath::Pow(C.G, 2.2f), FMath::Pow(C.B, 2.2f), C.A); };
	const FLinearColor Cd = Lin(ColCD ? *ColCD : Col), Ca = Lin(Col);
	FCanvasUVTri T;
	T.V0_Pos = A; T.V1_Pos = B; T.V2_Pos = C; T.V0_Color = Ca; T.V1_Color = Ca; T.V2_Color = Cd;
	Shapes.Add(T);
	T.V0_Pos = A; T.V1_Pos = C; T.V2_Pos = D; T.V0_Color = Ca; T.V1_Color = Cd; T.V2_Color = Cd;
	Shapes.Add(T);
}

void AKfHUD::FlushShapes()
{
	if (!Canvas || Shapes.Num() == 0) return;
	FCanvasTriangleItem T(Shapes, GWhiteTexture);
	T.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(T);
	Shapes.Reset();
}

void AKfHUD::DrawHealthBar(const AKfPlayer* P, float X, float Y, float S, float Dt)
{
	const UKfHealthComponent* L = P->Life;
	const float Max = L ? FMath::Max(1.f, L->GetMaxHealth()) : 100.f;
	const float Hp = FMath::Clamp(P->GetHealth(), 0.f, Max);
	if (Front < 0) { Front = Trail = LastHealth = Hp; }
	// a hit: the trail waits where the health was, then drains; healing eases the front up
	if (Hp < LastHealth - 0.01f) { Trail = FMath::Max(Trail, LastHealth); TrailHold = 0.55f; }
	LastHealth = Hp;
	Front = Hp < Front ? Hp : FMath::FInterpConstantTo(Front, Hp, Dt, Max * 0.6f);
	TrailHold -= Dt;
	if (TrailHold <= 0) Trail = FMath::FInterpConstantTo(Trail, Front, Dt, Max * 0.45f);
	Trail = FMath::Max(Trail, Front);
	const float F = Front / Max, Tf = Trail / Max;
	const bool bLow = F < 0.3f && Hp > 0;
	const bool bRegen = L && L->bRegenerate && Hp > 0 && Hp < Max * L->RegenLimit && L->GetTimeSinceDamage() >= L->RegenDelay;
	Pulse += Dt;

	// colour by state: cyan when healthy, amber when hurt, red when low
	const FLinearColor Ok(0.25f, 0.95f, 0.85f), Warn(1.f, 0.68f, 0.18f), Bad(1.f, 0.22f, 0.2f);
	// cyan above 2/3, amber from half down, red under a quarter; short blends (by hue, not through grey)
	FLinearColor Fill = F > 0.5f ? FLinearColor::LerpUsingHSV(Warn, Ok, FMath::SmoothStep(0.5f, 0.66f, F))
		: FLinearColor::LerpUsingHSV(Bad, Warn, FMath::SmoothStep(0.22f, 0.32f, F));
	if (bLow) Fill = FMath::Lerp(Fill, FLinearColor::White, 0.25f * (0.5f + 0.5f * FMath::Sin(Pulse * 9.f)));

	const int32 Segs = 10;
	const float Bh = 12.f * S, Skew = 7.f * S, Gap = 3.f * S, SegW = 27.f * S;
	const float Bw = Segs * SegW + (Segs - 1) * Gap;
	auto Para = [&](float X0, float X1, float Yt, float H, const FLinearColor& C, const FLinearColor* C2 = nullptr)
	{
		// a slanted strip from X0 to X1 (bottom edge), H tall, leaning right
		Quad(FVector2D(X0 + Skew, Yt), FVector2D(X1 + Skew, Yt), FVector2D(X1, Yt + H), FVector2D(X0, Yt + H), C, C2);
	};
	// the plate behind it, fading out to the right, and an accent stripe at its left end
	const float Px = X - 14.f * S, Py = Y - 34.f * S, Ph = 34.f * S + Bh + 12.f * S, Pw = Bw + 120.f * S;
	{
		const FLinearColor A(0.04f, 0.06f, 0.08f, 0.62f), B(0.04f, 0.06f, 0.08f, 0.f);
		const float Pm = Px + Pw * 0.62f;
		Quad(FVector2D(Px + Skew * 2, Py), FVector2D(Pm + Skew * 2, Py), FVector2D(Pm, Py + Ph), FVector2D(Px, Py + Ph), A);
		// the right end fades out (left edge solid, right edge clear)
		Quad(FVector2D(Pm, Py + Ph), FVector2D(Pm + Skew * 2, Py), FVector2D(Px + Pw + Skew * 2, Py), FVector2D(Px + Pw, Py + Ph), A, &B);
		const FLinearColor Acc = Fill.CopyWithNewOpacity(0.95f);
		Quad(FVector2D(Px + Skew * 2, Py), FVector2D(Px + Skew * 2 + 3.f * S, Py), FVector2D(Px + 3.f * S, Py + Ph), FVector2D(Px, Py + Ph), Acc);
	}
	// segments: empty, trail (what the last hit took), filled, with a bright leading edge while refilling
	for (int32 i = 0; i < Segs; ++i)
	{
		const float X0 = X + i * (SegW + Gap), X1 = X0 + SegW;
		const float A = float(i) / Segs, B = float(i + 1) / Segs;
		Para(X0, X1, Y, Bh, FLinearColor(1.f, 1.f, 1.f, 0.08f));
		if (Tf > A && Tf > F)
		{
			const float T0 = FMath::Clamp((F - A) / (B - A), 0.f, 1.f), T1 = FMath::Clamp((Tf - A) / (B - A), 0.f, 1.f);
			if (T1 > T0) Para(FMath::Lerp(X0, X1, T0), FMath::Lerp(X0, X1, T1), Y, Bh, FLinearColor(1.f, 0.3f, 0.22f, 0.9f));   // the chunk the hit took
		}
		if (F > A)
		{
			const float T1 = FMath::Clamp((F - A) / (B - A), 0.f, 1.f);
			const FLinearColor Top = FMath::Lerp(Fill, FLinearColor::White, 0.18f), Bot = Fill * FLinearColor(0.75f, 0.75f, 0.75f, 1.f);
			Para(X0, FMath::Lerp(X0, X1, T1), Y, Bh, Top, &Bot);
		}
	}
	if (bRegen && F < 1.f)
	{
		// refilling: a glow riding the leading edge
		const float Ex = X + F * Segs * (SegW + Gap) - Gap * F;
		const float G = 0.55f + 0.45f * FMath::Sin(Pulse * 6.f);
		Para(Ex - 2.f * S, Ex + 2.f * S, Y - 3.f * S, Bh + 6.f * S, FLinearColor(0.8f, 1.f, 0.97f, 0.9f * G));
	}
	// a thin line under the bar
	Para(X, X + Bw, Y + Bh + 4.f * S, 1.5f * S, Fill.CopyWithNewOpacity(0.35f));
	FlushShapes();

	// label and number
	const FLinearColor Label(0.78f, 0.84f, 0.88f, 0.9f);
	Text(TEXT("INTEGRITY"), X + Skew, Y - 25.f * S, Label, 0.8f * S);
	const FString Num = FString::Printf(TEXT("%d"), FMath::CeilToInt(Hp));
	Text(Num, X + Bw + 18.f * S, Y - 14.f * S, bLow ? Bad : FLinearColor(0.95f, 0.98f, 1.f), 1.7f * S);
	Text(FString::Printf(TEXT("/ %d"), FMath::RoundToInt(Max)), X + Bw + 18.f * S + (Num.Len() * 15.f + 8.f) * S, Y - 3.f * S, Label * FLinearColor(1, 1, 1, 0.7f), 0.8f * S);
	if (bRegen) Text(TEXT("REGENERATING"), X + Skew + 95.f * S, Y - 25.f * S, Ok.CopyWithNewOpacity(0.5f + 0.4f * FMath::Sin(Pulse * 4.f)), 0.8f * S);
	else if (bLow) Text(TEXT("CRITICAL"), X + Skew + 95.f * S, Y - 25.f * S, Bad.CopyWithNewOpacity(0.6f + 0.4f * FMath::Sin(Pulse * 9.f)), 0.8f * S);
}

void AKfHUD::DrawDamageEdges(const AKfPlayer* P, float Dt)
{
	// a hit, or low health, reddens the edges of the screen instead of the whole view
	const float Max = P->Life ? FMath::Max(1.f, P->Life->GetMaxHealth()) : 100.f;
	const float F = P->GetHealth() / Max;
	EdgeLow = FMath::FInterpTo(EdgeLow, F < 0.3f && !P->IsDead() ? (0.35f + 0.15f * FMath::Sin(Pulse * 5.f)) * (1.f - F / 0.3f * 0.5f) : 0.f, Dt, 6.f);
	const float A = FMath::Clamp(0.55f * P->HurtFlash + EdgeLow, 0.f, 0.8f);
	if (A <= 0.01f) return;
	const float W = Canvas->ClipX, H = Canvas->ClipY, E = H * 0.22f;
	const FLinearColor C(0.55f, 0.f, 0.02f, A), N(0.55f, 0.f, 0.02f, 0.f);
	Quad(FVector2D(0, 0), FVector2D(W, 0), FVector2D(W - E, E), FVector2D(E, E), C, &N);              // top
	Quad(FVector2D(W, H), FVector2D(0, H), FVector2D(E, H - E), FVector2D(W - E, H - E), C, &N);      // bottom
	Quad(FVector2D(0, H), FVector2D(0, 0), FVector2D(E, E), FVector2D(E, H - E), C, &N);              // left
	Quad(FVector2D(W, 0), FVector2D(W, H), FVector2D(W - E, H - E), FVector2D(W - E, E), C, &N);      // right
	FlushShapes();
}

float AKfHUD::TextWidth(const FString& S, float Scale) const
{
	float Wd = 0, Ht = 0;
	if (Canvas && GEngine) Canvas->TextSize(GEngine->GetMediumFont(), S, Wd, Ht, Scale, Scale);
	return Wd;
}

void AKfHUD::DrawWeaponPanel(AKfPlayer* P, float R, float Y, float S)
{
	UKfWeaponComponent* Wp = P->Weapon == EKfWeapon::Cutter ? (UKfWeaponComponent*)P->Cutter : P->Weapon == EKfWeapon::Rifle ? (UKfWeaponComponent*)P->Rifle : (UKfWeaponComponent*)P->SwordWeapon;
	if (!Wp) return;
	const FLinearColor Amb(1.f, 0.7f, 0.2f), Bad(1.f, 0.22f, 0.2f), Ok(0.25f, 0.95f, 0.85f), Label(0.78f, 0.84f, 0.88f, 0.9f);
	const bool bAmmo = Wp->bUsesAmmo;
	const int32 Mag = FMath::Max(1, Wp->MagazineSize), Ammo = Wp->GetAmmo(), Res = Wp->GetReserve();
	const bool bReload = bAmmo && Wp->IsReloading();
	const bool bEmpty = bAmmo && Ammo <= 0 && !bReload, bLowMag = bAmmo && !bReload && Ammo > 0 && Ammo * 4 <= Mag;
	const float Bh = 12.f * S, Skew = 7.f * S;
	const float PipsW = 230.f * S, IconW = 64.f * S;
	const float PipsR = R - IconW, PipsL = PipsR - PipsW;
	auto Para = [&](float X0, float X1, float Yt, float H, const FLinearColor& C, const FLinearColor* C2 = nullptr)
	{
		Quad(FVector2D(X0 + Skew, Yt), FVector2D(X1 + Skew, Yt), FVector2D(X1, Yt + H), FVector2D(X0, Yt + H), C, C2);
	};
	FLinearColor Acc = bEmpty ? Bad : bLowMag ? FMath::Lerp(Amb, Bad, 0.5f) : Amb;
	if (bEmpty || bLowMag) Acc = FMath::Lerp(Acc, FLinearColor::White, 0.2f * (0.5f + 0.5f * FMath::Sin(Pulse * 9.f)));

	// the plate: solid at the right, fading out to the left; the accent stripe at its right end
	const float Pw = PipsW + IconW + 175.f * S, Py = Y - 34.f * S, Ph = 34.f * S + Bh + 12.f * S, Px = R + 14.f * S - Pw;
	{
		const FLinearColor A(0.04f, 0.06f, 0.08f, 0.62f), B(0.04f, 0.06f, 0.08f, 0.f);
		const float Pm = Px + Pw * 0.16f;
		Quad(FVector2D(Pm, Py + Ph), FVector2D(Pm + Skew * 2, Py), FVector2D(R + 14.f * S + Skew * 2, Py), FVector2D(R + 14.f * S, Py + Ph), A);
		Quad(FVector2D(Pm + Skew * 2, Py), FVector2D(Pm, Py + Ph), FVector2D(Px, Py + Ph), FVector2D(Px + Skew * 2, Py), A, &B);
		const float Ex = R + 14.f * S;
		Quad(FVector2D(Ex - 3.f * S + Skew * 2, Py), FVector2D(Ex + Skew * 2, Py), FVector2D(Ex, Py + Ph), FVector2D(Ex - 3.f * S, Py + Ph), Acc.CopyWithNewOpacity(0.95f));
	}
	// the magazine: a slanted pip per round (a reload sweeps across them); a melee weapon has a plain strip
	if (bAmmo)
	{
		const float Shown = AmmoShown < 0 ? Ammo : AmmoShown;
		const float Gap = (Mag > 20 ? 2.f : 3.f) * S, PipW = (PipsW - (Mag - 1) * Gap) / Mag;
		const float Rp = bReload ? Wp->GetReloadProgress() : 0.f;
		for (int32 i = 0; i < Mag; ++i)
		{
			const float X0 = PipsL + i * (PipW + Gap), X1 = X0 + PipW;
			Para(X0, X1, Y, Bh, FLinearColor(1.f, 1.f, 1.f, 0.08f));
			if (bReload)
			{
				const float T = FMath::Clamp(Rp * Mag - i, 0.f, 1.f);
				if (T > 0) Para(X0, FMath::Lerp(X0, X1, T), Y, Bh, Label.CopyWithNewOpacity(0.55f));
			}
			else if (i < Ammo)
			{
				const FLinearColor Top = FMath::Lerp(Acc, FLinearColor::White, 0.18f), Bot = Acc * FLinearColor(0.75f, 0.75f, 0.75f, 1.f);
				Para(X0, X1, Y, Bh, Top, &Bot);
			}
			else if (i < Shown) Para(X0, X1, Y, Bh, FLinearColor(1.f, 0.92f, 0.85f, 0.55f * (Shown - i)));   // a round just spent
		}
	}
	else Para(PipsL, PipsR, Y, Bh, Acc.CopyWithNewOpacity(0.22f));
	Para(PipsL, PipsR, Y + Bh + 4.f * S, 1.5f * S, Acc.CopyWithNewOpacity(0.35f));
	FlushShapes();

	// the icon: the same line art as the weapon wheel
	Wp->DrawWheelIcon(Canvas, FVector2D(R - IconW * 0.42f, Y - 6.f * S), 46.f * S, FLinearColor(0.95f, 0.98f, 1.f, 0.95f));

	// name and mode above the pips
	const FString Name = Wp->GetDisplayName().ToString().ToUpper();
	Text(Name, PipsL + Skew, Y - 25.f * S, Label, 0.8f * S);
	FString Mode;
	FLinearColor ModeC = Label * FLinearColor(1, 1, 1, 0.7f);
	if (bReload) { Mode = FString::Printf(TEXT("RELOADING  %d%%"), FMath::RoundToInt(Wp->GetReloadProgress() * 100.f)); ModeC = Label; }
	else if (bEmpty) { Mode = Res > 0 ? TEXT("EMPTY - R TO RELOAD") : TEXT("EMPTY - NO ROUNDS LEFT"); ModeC = Bad.CopyWithNewOpacity(0.6f + 0.4f * FMath::Sin(Pulse * 9.f)); }
	else if (P->Weapon == EKfWeapon::Cutter) { Mode = P->Cutter->IsSpinning() ? TEXT("SPINNING - RELEASE TO FIRE") : FString::Printf(TEXT("CUT %d DEG"), FMath::RoundToInt(P->Cutter->GetCutAngle())); if (P->Cutter->IsSpinning()) ModeC = Ok; }
	else if (P->Weapon == EKfWeapon::Rifle) Mode = P->Rifle->IsFullAuto() ? TEXT("AUTO") : TEXT("SINGLE");
	else Mode = TEXT("SLASH FOLLOWS THE MOUSE");
	Text(Mode, PipsL + Skew + TextWidth(Name, 0.8f * S) + 14.f * S, Y - 25.f * S, ModeC, 0.8f * S);

	// the count, right-aligned against the pips: magazine big, reserve small
	if (bAmmo)
	{
		const FString Res_ = FString::Printf(TEXT("/ %d"), Res), Num = FString::Printf(TEXT("%d"), Ammo);
		const float Rw = TextWidth(Res_, 0.8f * S), Nw = TextWidth(Num, 1.7f * S);
		const float Rx = PipsL - 16.f * S - Rw;
		Text(Res_, Rx, Y - 3.f * S, (Res > 0 ? Label * FLinearColor(1, 1, 1, 0.7f) : Bad), 0.8f * S);
		Text(Num, Rx - 6.f * S - Nw, Y - 14.f * S, bEmpty ? Bad : bLowMag ? Acc : FLinearColor(0.95f, 0.98f, 1.f), 1.7f * S);
	}

	// the grab's hint: a chip above the panel
	FString Grab;
	if (P->Grabber->IsHolding()) Grab = TEXT("HOLDING    LMB THROW    F PIN    RELEASE E DROP");
	else if (P->Grabber->GetTarget()) Grab = TEXT("E   GRAB");
	if (!Grab.IsEmpty())
	{
		const float Gw = TextWidth(Grab, 0.8f * S) + 28.f * S, Gy = Py - 30.f * S, Gh = 22.f * S, Gx = R + 14.f * S - Gw;
		Quad(FVector2D(Gx + Skew, Gy), FVector2D(Gx + Gw + Skew, Gy), FVector2D(Gx + Gw, Gy + Gh), FVector2D(Gx, Gy + Gh), FLinearColor(0.04f, 0.06f, 0.08f, 0.62f));
		Quad(FVector2D(Gx + Skew, Gy), FVector2D(Gx + Skew + 3.f * S, Gy), FVector2D(Gx + 3.f * S, Gy + Gh), FVector2D(Gx, Gy + Gh), FLinearColor(0.75f, 0.45f, 1.f, 0.95f));  // the grab's purple
		FlushShapes();
		Text(Grab, Gx + 16.f * S, Gy + 3.f * S, FLinearColor(0.9f, 0.85f, 1.f, 0.95f), 0.8f * S);
	}
}

void AKfHUD::DrawJetGauge(const AKfPlayer* P, float X, float Y, float S, float Dt)
{
	const float Fuel = P->GetJetFuel();
	// in while it is in use or refilling, out a moment after it is full again
	JetShown = FMath::FInterpTo(JetShown, (Fuel < 0.999f || P->IsJetting()) ? 1.f : 0.f, Dt, Fuel < 0.999f ? 10.f : 2.5f);
	if (JetShown < 0.01f) return;
	const float A = JetShown, Skew = 4.f * S, Bh = 5.f * S, Bw = 200.f * S;
	const FLinearColor Jet(0.45f, 0.75f, 1.f), Low(1.f, 0.68f, 0.18f), Bad(1.f, 0.22f, 0.2f);
	FLinearColor C = Fuel > 0.3f ? Jet : FLinearColor::LerpUsingHSV(Bad, Low, FMath::Clamp(Fuel / 0.3f, 0.f, 1.f));
	if (Fuel <= 0.f) C = Bad.CopyWithNewOpacity(0.55f + 0.45f * FMath::Sin(Pulse * 10.f));
	auto Para = [&](float X0, float X1, const FLinearColor& Col, const FLinearColor* Col2 = nullptr)
	{
		Quad(FVector2D(X0 + Skew, Y), FVector2D(X1 + Skew, Y), FVector2D(X1, Y + Bh), FVector2D(X0, Y + Bh), Col, Col2);
	};
	Para(X - 3.f * S, X + Bw + 3.f * S, FLinearColor(0.04f, 0.06f, 0.08f, 0.6f * A));
	Para(X, X + Bw, FLinearColor(1.f, 1.f, 1.f, 0.08f * A));
	if (Fuel > 0.f)
	{
		const FLinearColor Top = FMath::Lerp(C, FLinearColor::White, P->IsJetting() ? 0.35f : 0.15f).CopyWithNewOpacity(A * C.A), Bot = (C * 0.8f).CopyWithNewOpacity(A * C.A);
		Para(X, X + Bw * Fuel, Top, &Bot);
	}
	FlushShapes();
	Text(TEXT("JET"), X + Bw + 12.f * S, Y - 5.f * S, FLinearColor(0.78f, 0.84f, 0.88f, 0.85f * A), 0.7f * S);
}

void AKfHUD::KfHudDemo()
{
	if (AKfGameMode* GM = GetWorld()->GetAuthGameMode<AKfGameMode>(); GM && GM->IsLeaving()) { AKfGameMode::PendingExec = TEXT("KfHudDemo"); return; }
	DemoT = 0.f; DemoStep = 0;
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
		// health (scaled with the screen height, 1 at 900 px)
		const float Dt = FMath::Min((float)FApp::GetDeltaTime(), 0.1f);
		const float Us = FMath::Clamp(H / 900.f, 0.75f, 2.f);
		DrawDamageEdges(P, Dt);
		const float Bx = 36.f * Us, By = H - 48.f * Us;
		DrawHealthBar(P, Bx, By, Us, Dt);
		DrawJetGauge(P, Bx - 6.f * Us, By - 50.f * Us, Us, Dt);
		{
			// the magazine count eases down, so spent rounds fade out of their pips
			const UKfWeaponComponent* Cur = P->Weapon == EKfWeapon::Cutter ? (UKfWeaponComponent*)P->Cutter : P->Weapon == EKfWeapon::Rifle ? (UKfWeaponComponent*)P->Rifle : nullptr;
			const float A = Cur ? (float)Cur->GetAmmo() : 0.f;
			AmmoShown = (AmmoShown < 0 || A > AmmoShown || LastWeapon != (int32)P->Weapon) ? A : FMath::FInterpConstantTo(AmmoShown, A, Dt, 20.f);
			LastWeapon = (int32)P->Weapon;
		}
		DrawWeaponPanel(P, W - 36.f * Us, By, Us);
		if (P->Rewind && P->Rewind->IsHeld())
		{
			// the rewind, under the crosshair: what it is doing
			const EKfRewindState St = P->Rewind->GetState();
			const FString Msg = St == EKfRewindState::Rewinding ? FString::Printf(TEXT("REWIND  %d"), FMath::Max(1, P->Rewind->GetCutsLeft()))
				: St == EKfRewindState::Done ? FString(TEXT("WHOLE AGAIN")) : FString(TEXT("NOTHING CUT THERE"));
			const FLinearColor C = St == EKfRewindState::NoTarget ? FLinearColor(0.75f, 0.78f, 0.8f, 0.7f) : FLinearColor(1.f, 0.72f, 0.25f, 0.95f);
			const float Mw = TextWidth(Msg, 1.15f * Us);
			Text(Msg, Cx - Mw / 2, Cy + 70.f * Us, C, 1.15f * Us);
		}
		if (!P->LastAction.IsEmpty())
		{
			// the last thing that happened, small, at the bottom centre
			const float Lw = TextWidth(P->LastAction, 0.8f * Us);
			Text(P->LastAction, Cx - Lw / 2, H - 30.f * Us, FLinearColor(0.78f, 0.84f, 0.88f, 0.75f), 0.8f * Us);
		}
		if (P->IsDead())
		{
			DrawRect(FLinearColor(0, 0, 0, 0.55f), 0, 0, W, H);
			Text(TEXT("OVERRUN"), Cx - 70, Cy - 40, Red, 2.f);
			Text(TEXT("Enter: restart    Esc: quit"), Cx - 120, Cy + 10, Dim);
		}
		if (P->bShowHelp)
		{
			const TCHAR* Lines[] = {
				TEXT("WASD move   Shift sprint   Space jump (hold in the air: jetpack)   Mouse look"),
				TEXT("1 gun (1 again or B: Kerf Cutter / assault rifle)   2 Sword   wheel / Q switch   hold Tab: weapon wheel (mouse picks)   V melee"),
				TEXT("LMB fire   RMB aim   R reload   Cutter aiming: hold LMB to spin the cut, release to fire; wheel turns it"),
				TEXT("MMB: cutter flips the cut 90 deg, rifle auto / single   Sword: LMB slash along the mouse, RMB overhead"),
				TEXT("Hold E: grab what is under the crosshair, LMB throws it, F hurls it to pin it with lightning (10 s), release E to drop"),
				TEXT("Hold G: rewind what you cut under the crosshair (pieces fly back together; a Hollow gets its limbs back)"),
				TEXT("F1 cut-loop overlay   F2 comic look on / off   H hide help   Esc quit"),
			};
			float Y = 20.f;
			for (const TCHAR* L : Lines) { Text(L, 30, Y, Dim, 0.85f); Y += 20.f; }
		}
	}
	if (!KfMonster::Get().bValid)
	{
		// no body for the Hollows at all (the open character ships with the repository, so it was removed)
		Text(TEXT("No Hollow body found: no Hollows will come."), Cx - 200, 150, Amber);
		Text(TEXT("Content/Kerfline/Characters/OpenMan is missing: restore it from the repository (see README.md, The open character)."), Cx - 460, 174, Dim, 0.85f);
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
			// the player's bar in small: slanted, on a dark strip, red to amber with health
			const float Frac = FMath::Clamp(Ho->GetHealth() / AKfHollow::MaxHealth, 0.f, 1.f), Bw2 = 60.f, Bh2 = 5.f, Sk = 3.f;
			const float X0 = S.X - Bw2 / 2, Y0 = S.Y;
			Quad(FVector2D(X0 - 2 + Sk, Y0 - 2), FVector2D(X0 + Bw2 + 2 + Sk, Y0 - 2), FVector2D(X0 + Bw2 + 2, Y0 + Bh2 + 2), FVector2D(X0 - 2, Y0 + Bh2 + 2), FLinearColor(0.f, 0.f, 0.f, 0.55f));
			const FLinearColor Hc = FMath::Lerp(Red, Amber, Frac);
			Quad(FVector2D(X0 + Sk, Y0), FVector2D(X0 + Bw2 * Frac + Sk, Y0), FVector2D(X0 + Bw2 * Frac, Y0 + Bh2), FVector2D(X0, Y0 + Bh2), FMath::Lerp(Hc, FLinearColor::White, 0.15f), &Hc);
		}
		FlushShapes();
		const FKfSliceStats& S = GM->Stats();
		Text(FString::Printf(TEXT("cuts %d  last: %s"), S.Cuts, *S.LastTarget), W - 360, 50, Dim, 0.8f);
		Text(FString::Printf(TEXT("slice %.2f ms (worker)  latency %.1f ms  commit %.2f ms"), S.LastSliceMs, S.LastLatencyMs, S.LastCommitMs), W - 360, 68, Dim, 0.8f);
		Text(FString::Printf(TEXT("tris %d -> %d  pieces %d  loops %d  holes %d  repaired %d"), S.LastTrisIn, S.LastTrisOut, S.LastFragments, S.LastLoops, S.LastHoles, S.LastRepaired), W - 360, 86, Dim, 0.8f);
		Text(FString::Printf(TEXT("pending %d  debris %d"), S.Pending, S.Pieces), W - 360, 104, Dim, 0.8f);
		if (GM->WaveBanner > 0) Text(FString::Printf(TEXT("WAVE %d"), GM->Wave), Cx - 60, H * 0.25f, FLinearColor(1, 0.6f, 0.2f, FMath::Min(1.f, GM->WaveBanner)), 2.f);
	}
	if (DemoT >= 0 && P && P->Life)
	{
		// KfHudDemo: full, a heavy hit (trail visible), drained, low (pulsing), refilling
		DemoT += FMath::Min((float)FApp::GetDeltaTime(), 0.1f);
		auto Shot = [](const TCHAR* N) { FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("Kerfline_Hud_%s.png"), N), false, false); };
		struct FStep { float At; int32 Op; const TCHAR* Name; };
		static const FStep Steps[] = { { 1.0f, 0, TEXT("1_full") }, { 1.6f, 1, nullptr }, { 1.75f, 2, TEXT("2_hit") }, { 3.2f, 2, TEXT("3_after") },
			{ 3.4f, 3, nullptr }, { 3.55f, 2, TEXT("4_low") }, { 9.5f, 2, TEXT("5_refilling") },
			{ 10.0f, 0, nullptr }, { 10.1f, 5, nullptr }, { 10.6f, 2, TEXT("6_cutter") }, { 10.8f, 6, nullptr }, { 11.3f, 2, TEXT("7_cutter_low") },
			{ 11.5f, 7, nullptr }, { 12.3f, 2, TEXT("8_rifle") }, { 12.5f, 8, nullptr }, { 13.4f, 2, TEXT("9_rifle_empty") }, { 13.6f, 9, nullptr },
			{ 14.3f, 2, TEXT("10_reloading") }, { 14.6f, 10, nullptr }, { 15.3f, 2, TEXT("11_sword") }, { 15.8f, 4, nullptr } };
		while (DemoStep < UE_ARRAY_COUNT(Steps) && DemoT >= Steps[DemoStep].At)
		{
			const FStep& St = Steps[DemoStep++];
			UKfHealthComponent* L = P->Life;
			switch (St.Op)
			{
			case 0: if (L->IsDead()) L->Revive(1.f); L->SetHealth(L->GetMaxHealth()); break;
			case 1: P->TakeHit(38.f, P->GetActorLocation() + P->GetActorForwardVector() * 100.0); break;
			case 3: P->TakeHit(46.f, P->GetActorLocation() + P->GetActorForwardVector() * 100.0); break;
			case 5: P->SelectWeapon(EKfWeapon::Cutter); P->Cutter->SetAmmo(10, 60); break;
			case 6: P->Cutter->SetAmmo(2, 60); break;
			case 7: P->SelectWeapon(EKfWeapon::Rifle); P->Rifle->SetAmmo(30, 210); break;
			case 8: P->Rifle->SetAmmo(0, 210); break;
			case 9: P->Rifle->StartReload(); break;
			case 10: P->SelectWeapon(EKfWeapon::Sword); break;
			case 4: DemoT = -1.f; if (FParse::Param(FCommandLine::Get(), TEXT("KfAutoQuit"))) if (APlayerController* PC = GetOwningPlayerController()) PC->ConsoleCommand(TEXT("quit")); break;
			default: break;
			}
			if (St.Name) Shot(St.Name);
			if (DemoT < 0) break;
		}
	}
}
