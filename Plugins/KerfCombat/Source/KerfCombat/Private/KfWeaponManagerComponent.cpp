// Kerf Combat - weapon manager.
#include "KfWeaponManagerComponent.h"
#include "KfHoldAbility.h"
#include "KfView.h"
#include "KfWeaponComponent.h"
#include "KfUISound.h"
#include "CanvasItem.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "GlobalRenderResources.h"

DEFINE_LOG_CATEGORY_STATIC(LogKfWeapons, Log, All);

UKfWeaponManagerComponent::UKfWeaponManagerComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
	bAutoActivate = true;
}

// ------------------------------------------------------------------- weapons
TArray<UKfWeaponComponent*> UKfWeaponManagerComponent::GetWeapons() const
{
	TArray<UKfWeaponComponent*> Out;
	for (UKfWeaponComponent* W : Weapons) Out.Add(W);
	return Out;
}

void UKfWeaponManagerComponent::RefreshWeapons()
{
	AActor* Owner = GetOwner();
	if (!Owner) return;
	TArray<UKfWeaponComponent*> Found;
	Owner->GetComponents<UKfWeaponComponent>(Found);
	// numbered slots first (in number order), then the rest take the free numbers in component order
	TSet<int32> Taken;
	for (UKfWeaponComponent* W : Found) if (W->Slot > 0) Taken.Add(W->Slot);
	int32 Next = 1;
	for (UKfWeaponComponent* W : Found)
	{
		if (W->Slot > 0) continue;
		while (Taken.Contains(Next)) ++Next;
		W->Slot = Next;
		Taken.Add(Next);
	}
	Found.StableSort([](const UKfWeaponComponent& A, const UKfWeaponComponent& B) { return A.Slot < B.Slot; });
	Weapons.Reset();
	for (UKfWeaponComponent* W : Found)
	{
		Weapons.Add(W);
		W->bManaged = true;
		if (W != Current) { W->bEquipped = false; W->OnUnequipped(); }
	}
	if (!Current || !Weapons.Contains(Current))
	{
		Current = nullptr;
		if (Weapons.Num()) EquipWeapon(Weapons[0]);
	}
}

void UKfWeaponManagerComponent::EquipWeapon(UKfWeaponComponent* W)
{
	if (W == Current || (W && !Weapons.Contains(W))) return;
	UKfWeaponComponent* Old = Current;
	if (Old)
	{
		// the old weapon lets go of everything (a held cutter spin is cancelled, not fired)
		if (bAim) Old->OnAimChanged(false);
		Old->bEquipped = false;
		Old->bSuppressReticle = false;
		Old->OnUnequipped();
		Last = Old;
	}
	Current = W;
	bFireHeld = false;
	if (W)
	{
		SlotLast.Add(W->Slot, W);
		W->bEquipped = true;
		W->OnEquipped();
		if (bAim) W->OnAimChanged(true);
	}
	OnWeaponChanged.Broadcast(W, Old);
}

TArray<UKfWeaponComponent*> UKfWeaponManagerComponent::GetWeaponsInSlot(int32 SlotNumber) const
{
	TArray<UKfWeaponComponent*> Out;
	for (UKfWeaponComponent* W : Weapons) if (W->Slot == SlotNumber) Out.Add(W);
	return Out;
}

bool UKfWeaponManagerComponent::EquipSlot(int32 SlotNumber)
{
	const TArray<UKfWeaponComponent*> Group = GetWeaponsInSlot(SlotNumber);
	if (Group.Num() == 0) return false;
	if (Current && Current->Slot == SlotNumber) { SwitchMode(); return true; } // already out: its next mode
	UKfWeaponComponent* Remembered = SlotLast.FindRef(SlotNumber).Get();
	EquipWeapon(Group.Contains(Remembered) ? Remembered : Group[0]);
	return true;
}

bool UKfWeaponManagerComponent::SwitchMode()
{
	if (!Current) return false;
	const TArray<UKfWeaponComponent*> Group = GetWeaponsInSlot(Current->Slot);
	if (Group.Num() < 2) return false;
	EquipWeapon(Group[(Group.IndexOfByKey(Current) + 1) % Group.Num()]);
	return true;
}

void UKfWeaponManagerComponent::CycleWeapon(int32 Dir)
{
	if (Weapons.Num() == 0 || Dir == 0) return;
	const int32 I = Current ? Weapons.IndexOfByKey(Current) : -1;
	const int32 N = Weapons.Num();
	EquipWeapon(Weapons[((I < 0 ? 0 : I + (Dir > 0 ? 1 : -1)) % N + N) % N]);
}

void UKfWeaponManagerComponent::SwapToLastWeapon()
{
	if (Last && Weapons.Contains(Last)) EquipWeapon(Last);
	else CycleWeapon(1);
}

// ------------------------------------------------------------------- actions
void UKfWeaponManagerComponent::FireInput(bool bPressed)
{
	if (bPressed)
	{
		if (bWheelOpen)
		{
			// a click on the wheel takes the weapon pointed at; its release is not the weapon's
			if (bWheelClickPicks && Weapons.IsValidIndex(WheelPick)) { SetWheelOpen(false, true); bFireSwallowed = true; }
			return;
		}
		// holding something: the click throws it, and its release belongs to the throw
		if (IKfHoldAbility* H = Hold(); H && H->IsHoldingSomething() && H->HoldThrow()) { bFireSwallowed = true; return; }
		bFireHeld = true;
		if (Current) Current->OnFirePressed();
		return;
	}
	if (bFireSwallowed) { bFireSwallowed = false; return; }
	if (!bFireHeld) return;
	bFireHeld = false;
	if (Current) Current->OnFireReleased();
}

void UKfWeaponManagerComponent::AimInput(bool bPressed)
{
	if (bWheelOpen && bPressed) { CancelWeaponWheel(); return; }   // right mouse closes the wheel, changing nothing
	const bool bWant = bToggleAim ? (bPressed ? !bAim : bAim) : bPressed;
	if (bWant == bAim) return;
	bAim = bWant;
	if (Current) Current->OnAimChanged(bAim);
}

void UKfWeaponManagerComponent::AltModeInput() { if (Current && !bWheelOpen) Current->OnAltMode(); }
void UKfWeaponManagerComponent::ReloadInput() { if (Current && !bWheelOpen) Current->OnReload(); }

void UKfWeaponManagerComponent::WheelInput(int32 Steps)
{
	if (Steps == 0 || bWheelOpen) return;
	if (bAim && Current && Current->OnWheelWhileAiming(Steps)) return;
	CycleWeapon(Steps > 0 ? -1 : 1); // wheel up: previous, wheel down: next
}

void UKfWeaponManagerComponent::WeaponWheelInput(bool bPressed) { SetWheelOpen(bPressed); }

void UKfWeaponManagerComponent::GrabInput(bool bPressed)
{
	IKfHoldAbility* H = Hold();
	if (!H || !bGrabAbility) return;
	if (bPressed) H->HoldStart();
	else H->HoldEnd();
}

void UKfWeaponManagerComponent::MeleeInput() { if (!bWheelOpen) OnMelee.Broadcast(); }

IKfHoldAbility* UKfWeaponManagerComponent::Hold() const
{
	return Cast<IKfHoldAbility>(HoldComp.Get());
}

// ------------------------------------------------------------------- weapon wheel
void UKfWeaponManagerComponent::SetWheelOpen(bool bOpen, bool bTake)
{
	if (bOpen == bWheelOpen) return;
	APlayerController* PC = KfView::LocalPlayer(GetOwner());
	if (bOpen)
	{
		if (Weapons.Num() < 2) return;
		bWheelOpen = true;
		WheelVec = FVector2D::ZeroVector;
		WheelPick = -1;
		WheelAnim = 0.f;
		if (PC) PC->SetIgnoreLookInput(true); // the mouse points at a weapon instead of turning the view
		SetTimeSlowed(true);
	}
	else
	{
		bWheelOpen = false;
		if (PC) PC->SetIgnoreLookInput(false);
		SetTimeSlowed(false);
		if (bTake && Weapons.IsValidIndex(WheelPick))
		{
			if (Weapons[WheelPick] != Current)
			{
				if (WheelPickSound) UGameplayStatics::PlaySound2D(this, WheelPickSound, WheelSoundVolume / 0.6f);
				else if (bBuiltInWheelSounds) KfUISound::Play(this, EKfUISound::Pick, WheelSoundVolume);
				++PickSounds;
			}
			EquipWeapon(Weapons[WheelPick]);
		}
	}
	OnWeaponWheel.Broadcast(bWheelOpen);
}

void UKfWeaponManagerComponent::CancelWeaponWheel() { SetWheelOpen(false, false); }

void UKfWeaponManagerComponent::SetTimeSlowed(bool bSlow)
{
	UWorld* W = GetWorld();
	if (!W || bSlow == bTimeSlowed) return;
	if (bSlow)
	{
		// slowing the whole world is only fair when there is nobody else in it
		if (WheelTimeDilation >= 0.999f || W->GetNetMode() != NM_Standalone || !W->GetWorldSettings()) return;
		SavedDilation = W->GetWorldSettings()->TimeDilation;
		UGameplayStatics::SetGlobalTimeDilation(this, SavedDilation * WheelTimeDilation);
		bTimeSlowed = true;
	}
	else
	{
		UGameplayStatics::SetGlobalTimeDilation(this, SavedDilation);
		bTimeSlowed = false;
	}
}

UKfWeaponComponent* UKfWeaponManagerComponent::GetWheelHover() const
{
	return bWheelOpen && Weapons.IsValidIndex(WheelPick) ? Weapons[WheelPick].Get() : nullptr;
}

void UKfWeaponManagerComponent::PointWheel(FVector2D Direction)
{
	if (!bWheelOpen || Direction.IsNearlyZero()) return;
	WheelVec = FVector2D(Direction.X, -Direction.Y).GetSafeNormal() * WheelRadius;
	UpdateWheelPick();
}

void UKfWeaponManagerComponent::PointWheelAt(UKfWeaponComponent* Weapon)
{
	const int32 I = Weapons.IndexOfByKey(Weapon);
	if (!bWheelOpen || I == INDEX_NONE) return;
	const float Ang = I * 2.f * PI / Weapons.Num();
	PointWheel(FVector2D(FMath::Sin(Ang), FMath::Cos(Ang)));
}

void UKfWeaponManagerComponent::UpdateWheelPick()
{
	const int32 N = Weapons.Num();
	// near the centre the last pick stays: letting the mouse drift back does not lose it
	if (N == 0 || WheelVec.Size() < WheelDeadZone * WheelRadius * WheelInnerFraction) return;
	const float Ang = FMath::Fmod(FMath::Atan2(WheelVec.X, -WheelVec.Y) + 2.f * PI, 2.f * PI); // 0 up, clockwise
	const float Sector = 2.f * PI / N;
	const int32 Pick = FMath::FloorToInt(FMath::Fmod(Ang + Sector * 0.5f, 2.f * PI) / Sector) % N;
	if (Pick == WheelPick) return;
	WheelPick = Pick;
	if (WheelHoverSound) UGameplayStatics::PlaySound2D(this, WheelHoverSound, WheelSoundVolume / 0.6f);
	else if (bBuiltInWheelSounds) KfUISound::Play(this, EKfUISound::Tick, WheelSoundVolume, Pick * 2);
	++HoverSounds;
}

void UKfWeaponManagerComponent::PostRenderHUD(AHUD* HUD, UCanvas* InCanvas)
{
	if (!bWheelOpen || !bDrawWeaponWheel || !HUD || HUD->GetOwningPlayerController() != KfView::LocalPlayer(GetOwner())) return;
	UCanvas* Canvas = KfView::HudCanvas(HUD, InCanvas);
	const int32 N = Weapons.Num();
	if (!Canvas || N == 0) return;

	const float Ease = 1.f - FMath::Square(1.f - WheelAnim);               // opens with a quick pop
	const float S = Canvas->ClipY / 1080.f;
	const float Grow = FMath::Lerp(0.85f, 1.f, Ease);
	const FVector2D C(Canvas->ClipX * 0.5f, Canvas->ClipY * 0.5f);
	const float Ro = WheelRadius * S * Grow, Ri = Ro * WheelInnerFraction;
	const float Sector = 2.f * PI / N;
	auto Fade = [Ease](FLinearColor Col, float A = 1.f) { Col.A *= A * Ease; return Col; };
	// angle 0 = up, growing clockwise (screen y points down)
	auto At = [&C](float Ang, float Rad) { return C + FVector2D(Rad * FMath::Sin(Ang), -Rad * FMath::Cos(Ang)); };

	TArray<FCanvasUVTri> Tris;
	auto Flush = [&]()
	{
		if (Tris.Num() == 0) return;
		FCanvasTriangleItem T(Tris, GWhiteTexture);
		T.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(T);
		Tris.Reset();
	};
	// a ring slice from A0 to A1, between radii R0 and R1, with straight gaps GapPx wide on its sides
	auto Wedge = [&](float A0, float A1, float R0, float R1, const FLinearColor& Col, float GapPx)
	{
		const int32 Seg = FMath::Max(2, FMath::CeilToInt((A1 - A0) / (2.f * PI) * 72.f));
		const float G0 = R0 > 1.f ? FMath::Min(GapPx * 0.5f / R0, (A1 - A0) * 0.3f) : 0.f, G1 = FMath::Min(GapPx * 0.5f / R1, (A1 - A0) * 0.3f);
		for (int32 k = 0; k < Seg; ++k)
		{
			const float T0 = float(k) / Seg, T1 = float(k + 1) / Seg;
			const FVector2D I0 = At(FMath::Lerp(A0 + G0, A1 - G0, T0), R0), I1 = At(FMath::Lerp(A0 + G0, A1 - G0, T1), R0);
			const FVector2D O0 = At(FMath::Lerp(A0 + G1, A1 - G1, T0), R1), O1 = At(FMath::Lerp(A0 + G1, A1 - G1, T1), R1);
			for (int32 h = 0; h < 2; ++h)
			{
				FCanvasUVTri Tr;
				Tr.V0_Pos = FVector2D(I0); Tr.V1_Pos = FVector2D(h ? O1 : O0); Tr.V2_Pos = FVector2D(h ? I1 : O1);
				Tr.V0_Color = Tr.V1_Color = Tr.V2_Color = Col;
				Tris.Add(Tr);
			}
		}
	};
	auto Arc = [&](float A0, float A1, float R, const FLinearColor& Col, float Th, float GapPx)
	{
		const float G = FMath::Min(GapPx * 0.5f / R, (A1 - A0) * 0.3f);
		const int32 Seg = FMath::Max(2, FMath::CeilToInt((A1 - A0) / (2.f * PI) * 72.f));
		for (int32 k = 0; k < Seg; ++k)
		{
			FCanvasLineItem L(At(FMath::Lerp(A0 + G, A1 - G, float(k) / Seg), R), At(FMath::Lerp(A0 + G, A1 - G, float(k + 1) / Seg), R));
			L.SetColor(Col);
			L.LineThickness = Th;
			Canvas->DrawItem(L);
		}
	};
	auto Text = [&](const FString& Str, UFont* Font, const FVector2D& Centre, const FLinearColor& Col, float Scale)
	{
		if (!Font || Str.IsEmpty()) return;
		float W = 0, H = 0;
		Canvas->StrLen(Font, Str, W, H);
		FCanvasTextItem T(Centre - FVector2D(W, H) * Scale * 0.5f, FText::FromString(Str), Font, Col);
		T.Scale = FVector2D(Scale, Scale);
		T.EnableShadow(FLinearColor(0, 0, 0, Col.A));
		Canvas->DrawItem(T);
	};
	auto AmmoText = [](const UKfWeaponComponent* W) -> FString
	{
		if (!W->bUsesAmmo) return FString();
		return W->bInfiniteReserve ? FString::Printf(TEXT("%d"), W->GetAmmo()) : FString::Printf(TEXT("%d | %d"), W->GetAmmo(), W->GetReserve());
	};
	UFont* Big = GEngine ? GEngine->GetLargeFont() : nullptr;
	UFont* Mid = GEngine ? GEngine->GetMediumFont() : nullptr;
	UFont* Small = GEngine ? GEngine->GetSmallFont() : nullptr;
	const float Gap = 6.f * S;

	// the world behind dims
	FCanvasTileItem Dim(FVector2D::ZeroVector, FVector2D(Canvas->ClipX, Canvas->ClipY), FLinearColor(0, 0, 0, 0.4f * Ease));
	Dim.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Dim);

	// slices
	for (int32 i = 0; i < N; ++i)
	{
		const float A0 = (i - 0.5f) * Sector, A1 = (i + 0.5f) * Sector;
		const bool bHover = i == WheelPick, bCur = Weapons[i] == Current;
		const float R1 = bHover ? Ro * 1.07f : Ro;
		FLinearColor Fill = WheelBackground;
		if (bCur) Fill = FMath::Lerp(Fill, WheelColor, 0.025f);
		if (bHover) { Fill = FMath::Lerp(WheelBackground, WheelHighlight, 0.07f); Fill.A = FMath::Max(WheelBackground.A, 0.8f); }
		Wedge(A0, A1, Ri, R1, Fade(Fill), Gap);
		if (bHover) Wedge(A0, A1, R1 - 6.f * S, R1, Fade(WheelHighlight, 0.95f), Gap);        // a bright rim on the one pointed at
		if (bCur) Wedge(A0, A1, Ri, Ri + 4.f * S, Fade(WheelColor, 0.7f), Gap);                // the one in hand: a bar on its inner edge
	}
	// the hub
	Wedge(0.f, 2.f * PI, 0.f, Ri - Gap, Fade(FLinearColor(0.f, 0.f, 0.f, 0.62f)), 0.f);
	Flush();

	for (int32 i = 0; i < N; ++i)
	{
		const UKfWeaponComponent* W = Weapons[i];
		const float A0 = (i - 0.5f) * Sector, A1 = (i + 0.5f) * Sector;
		const bool bHover = i == WheelPick, bCur = W == Current;
		const float R1 = bHover ? Ro * 1.07f : Ro;
		if (!bHover) Arc(A0, A1, R1, Fade(WheelColor, 0.35f), 1.5f * S, Gap);
		const FLinearColor Col = Fade(bHover ? WheelHighlight : WheelColor, bHover || bCur ? 1.f : 0.8f);
		// icon and name in the middle of the slice (the icon no wider than the slice there)
		const float Mid_R = (Ri + R1) * 0.5f;
		const float Chord = 2.f * Mid_R * FMath::Sin(FMath::Min(Sector * 0.5f, PI * 0.5f)) * 0.7f;
		const float IconSize = FMath::Min((R1 - Ri) * 0.62f, Chord) * (bHover ? 1.1f : 1.f);
		const FVector2D P = At(i * Sector, Mid_R);
		W->DrawWheelIcon(Canvas, P - FVector2D(0, 12.f * S), IconSize, Col);
		Text(FString::Printf(TEXT("%d  %s"), W->Slot, *W->GetDisplayName().ToString()), Mid, P + FVector2D(0, IconSize * 0.42f + 2.f * S), Col, S * 0.95f);
		const FString Ammo = AmmoText(W);
		if (!Ammo.IsEmpty()) Text(Ammo, Small, P + FVector2D(0, IconSize * 0.42f + 22.f * S), Fade(WheelColor, 0.75f), S);
	}

	// the hub tells what release would do
	const UKfWeaponComponent* Show = WheelPick >= 0 ? Weapons[WheelPick].Get() : Current.Get();
	if (Show)
	{
		const bool bSame = Show == Current;
		Text(Show->GetDisplayName().ToString(), Big, C - FVector2D(0, 16.f * S), Fade(WheelPick >= 0 && !bSame ? WheelHighlight : WheelColor), S);
		const FString Ammo = AmmoText(Show);
		Text(bSame ? (Ammo.IsEmpty() ? FString(TEXT("in hand")) : Ammo + TEXT("  -  in hand")) : Ammo, Mid, C + FVector2D(0, 14.f * S), Fade(WheelColor, 0.85f), S);
	}
	const FString Hint = WheelPick >= 0
		? FString::Printf(TEXT("release %s or click: take   right click: cancel"), *Keys.WeaponWheel.GetDisplayName().ToString())
		: FString(TEXT("move the mouse to a weapon"));
	Text(Hint, Mid, C + FVector2D(0, Ro * 1.07f + 26.f * S), Fade(WheelColor, 0.75f), S);

	// the pointer: a notch on the hub's edge facing where the mouse has gone
	if (WheelVec.Size() > 1.f)
	{
		const FVector2D D = WheelVec.GetSafeNormal(), Pp(-D.Y, D.X);
		const FLinearColor PCol = Fade(WheelPick >= 0 ? WheelHighlight : WheelColor);
		FCanvasUVTri Tr;
		Tr.V0_Pos = FVector2D(C + D * (Ri - Gap * 0.5f));
		Tr.V1_Pos = FVector2D(C + D * (Ri - Gap * 0.5f - 16.f * S) + Pp * 11.f * S);
		Tr.V2_Pos = FVector2D(C + D * (Ri - Gap * 0.5f - 16.f * S) - Pp * 11.f * S);
		Tr.V0_Color = Tr.V1_Color = Tr.V2_Color = PCol;
		Tris.Add(Tr);
		Flush();
	}
}

// ------------------------------------------------------------------- input
void UKfWeaponManagerComponent::BindInput(APlayerController* PC)
{
	UnbindInput();
	if (!PC) return;
	BoundPC = PC;
	UEnhancedInputLocalPlayerSubsystem* Sub = PC->GetLocalPlayer() ? ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()) : nullptr;
	bEnhanced = Sub && Cast<UEnhancedPlayerInput>(PC->PlayerInput) != nullptr;
	if (!bEnhanced)
	{
		UE_LOG(LogKfWeapons, Log, TEXT("Kf Weapon Manager: the project does not use Enhanced Input; reading keys directly"));
		return;
	}
	// every action you did not supply is made here and mapped to its key from Keys
	OwnContext = NewObject<UInputMappingContext>(this, TEXT("KfWeaponContext"));
	auto Make = [this](TObjectPtr<UInputAction> Yours, const FKey& Key, const TCHAR* Name) -> UInputAction*
	{
		if (Yours) return Yours;
		UInputAction* A = NewObject<UInputAction>(this, FName(FString::Printf(TEXT("KfIA_%s"), Name)));
		A->ValueType = EInputActionValueType::Boolean;
		if (Key.IsValid()) OwnContext->MapKey(A, Key);
		return A;
	};
	Live.Fire = Make(Actions.Fire, Keys.Fire, TEXT("Fire"));
	Live.Aim = Make(Actions.Aim, Keys.Aim, TEXT("Aim"));
	Live.AltMode = Make(Actions.AltMode, Keys.AltMode, TEXT("AltMode"));
	Live.Reload = Make(Actions.Reload, Keys.Reload, TEXT("Reload"));
	Live.NextWeapon = Make(Actions.NextWeapon, Keys.NextWeapon, TEXT("NextWeapon"));
	Live.PreviousWeapon = Make(Actions.PreviousWeapon, Keys.PreviousWeapon, TEXT("PreviousWeapon"));
	Live.LastWeapon = Make(Actions.LastWeapon, Keys.LastWeapon, TEXT("LastWeapon"));
	Live.WeaponWheel = Make(Actions.WeaponWheel, Keys.WeaponWheel, TEXT("WeaponWheel"));
	Live.Grab = Make(Actions.Grab, Keys.Grab, TEXT("Grab"));
	Live.Melee = Make(Actions.Melee, Keys.Melee, TEXT("Melee"));
	Live.SwitchMode = Make(Actions.SwitchMode, Keys.SwitchMode, TEXT("SwitchMode"));
	Live.Slots.Reset();
	const int32 NumSlots = FMath::Max(Keys.Slots.Num(), Actions.Slots.Num());
	for (int32 i = 0; i < NumSlots; ++i)
		Live.Slots.Add(Make(Actions.Slots.IsValidIndex(i) ? Actions.Slots[i] : nullptr, Keys.Slots.IsValidIndex(i) ? Keys.Slots[i] : FKey(), *FString::Printf(TEXT("Slot%d"), i + 1)));

	InputComp = NewObject<UEnhancedInputComponent>(GetOwner(), TEXT("KfWeaponInput"));
	InputComp->RegisterComponent();
	using ThisClass = UKfWeaponManagerComponent;
	InputComp->BindAction(Live.Fire, ETriggerEvent::Started, this, &ThisClass::FirePressed);
	InputComp->BindAction(Live.Fire, ETriggerEvent::Completed, this, &ThisClass::FireReleased);
	InputComp->BindAction(Live.Aim, ETriggerEvent::Started, this, &ThisClass::AimPressed);
	InputComp->BindAction(Live.Aim, ETriggerEvent::Completed, this, &ThisClass::AimReleased);
	InputComp->BindAction(Live.AltMode, ETriggerEvent::Started, this, &ThisClass::AltModeInput);
	InputComp->BindAction(Live.Reload, ETriggerEvent::Started, this, &ThisClass::ReloadInput);
	InputComp->BindAction(Live.NextWeapon, ETriggerEvent::Started, this, &ThisClass::WheelDown);
	InputComp->BindAction(Live.PreviousWeapon, ETriggerEvent::Started, this, &ThisClass::WheelUp);
	InputComp->BindAction(Live.LastWeapon, ETriggerEvent::Started, this, &ThisClass::SwapToLastWeapon);
	InputComp->BindAction(Live.WeaponWheel, ETriggerEvent::Started, this, &ThisClass::WheelPressed);
	InputComp->BindAction(Live.WeaponWheel, ETriggerEvent::Completed, this, &ThisClass::WheelReleased);
	InputComp->BindAction(Live.Grab, ETriggerEvent::Started, this, &ThisClass::GrabPressed);
	InputComp->BindAction(Live.Grab, ETriggerEvent::Completed, this, &ThisClass::GrabReleased);
	InputComp->BindAction(Live.Melee, ETriggerEvent::Started, this, &ThisClass::MeleeInput);
	InputComp->BindAction(Live.SwitchMode, ETriggerEvent::Started, this, &ThisClass::SwitchModeInput);
	for (int32 i = 0; i < Live.Slots.Num(); ++i)
		InputComp->BindAction(Live.Slots[i], ETriggerEvent::Started, this, &ThisClass::SlotInput, i);
	PC->PushInputComponent(InputComp);
	Sub->AddMappingContext(OwnContext, MappingPriority);
	if (MappingContext) Sub->AddMappingContext(MappingContext, MappingPriority);
}

void UKfWeaponManagerComponent::UnbindInput()
{
	APlayerController* PC = BoundPC.Get();
	if (PC)
	{
		if (InputComp) PC->PopInputComponent(InputComp);
		if (UEnhancedInputLocalPlayerSubsystem* Sub = PC->GetLocalPlayer() ? ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()) : nullptr)
		{
			if (OwnContext) Sub->RemoveMappingContext(OwnContext);
			if (MappingContext) Sub->RemoveMappingContext(MappingContext);
		}
	}
	if (InputComp) { InputComp->DestroyComponent(); InputComp = nullptr; }
	OwnContext = nullptr;
	BoundPC = nullptr;
	bEnhanced = false;
}

void UKfWeaponManagerComponent::PollKeys(APlayerController* PC)
{
	// the same layout without Enhanced Input
	auto Down = [PC](const FKey& K) { return K.IsValid() && PC->WasInputKeyJustPressed(K); };
	auto Up = [PC](const FKey& K) { return K.IsValid() && PC->WasInputKeyJustReleased(K); };
	if (Down(Keys.Fire)) FireInput(true);
	if (Up(Keys.Fire)) FireInput(false);
	if (Down(Keys.Aim)) AimInput(true);
	if (Up(Keys.Aim)) AimInput(false);
	if (Down(Keys.AltMode)) AltModeInput();
	if (Down(Keys.Reload)) ReloadInput();
	if (Down(Keys.PreviousWeapon)) WheelInput(1);
	if (Down(Keys.NextWeapon)) WheelInput(-1);
	if (Down(Keys.LastWeapon)) SwapToLastWeapon();
	if (Down(Keys.WeaponWheel)) WeaponWheelInput(true);
	if (Up(Keys.WeaponWheel)) WeaponWheelInput(false);
	if (Down(Keys.Grab)) GrabInput(true);
	if (Up(Keys.Grab)) GrabInput(false);
	if (Down(Keys.Melee)) MeleeInput();
	if (Down(Keys.SwitchMode)) SwitchModeInput();
	for (int32 i = 0; i < Keys.Slots.Num(); ++i) if (Down(Keys.Slots[i])) EquipSlot(i + 1);
}

// ------------------------------------------------------------------- lifetime
void UKfWeaponManagerComponent::BeginPlay()
{
	Super::BeginPlay();
	if (bGrabAbility && GetOwner())
	{
		// the first component that is a hold ability
		HoldComp = nullptr;
		for (UActorComponent* C : GetOwner()->GetComponents())
			if (C && C->GetClass()->ImplementsInterface(UKfHoldAbility::StaticClass())) { HoldComp = C; break; }
		if (IKfHoldAbility* H = Hold()) H->OnManagedByWeapons();
	}
	RefreshWeapons();
	HudHandle = AHUD::OnHUDPostRender.AddUObject(this, &UKfWeaponManagerComponent::PostRenderHUD);
}

void UKfWeaponManagerComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	AHUD::OnHUDPostRender.Remove(HudHandle);
	if (bWheelOpen) { bWheelOpen = false; if (APlayerController* PC = KfView::LocalPlayer(GetOwner())) PC->SetIgnoreLookInput(false); }
	SetTimeSlowed(false);
	UnbindInput();
	Super::EndPlay(Reason);
}

void UKfWeaponManagerComponent::TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(Dt, TickType, ThisTickFunction);
	APlayerController* PC = KfView::LocalPlayer(GetOwner());
	// (re)bind whenever the owner gets a new player controller (spawn, possession, restart)
	if (bHandleInput && PC != BoundPC.Get()) BindInput(PC);
	else if (!bHandleInput && BoundPC.IsValid()) UnbindInput();
	if (bHandleInput && PC && !bEnhanced) PollKeys(PC);

	if (bWheelOpen && PC)
	{
		WheelAnim = FMath::Min(1.f, WheelAnim + float(FApp::GetDeltaTime()) / 0.12f);   // real time: the world may be slowed
		float Dx = 0, Dy = 0;
		PC->GetInputMouseDelta(Dx, Dy);
		WheelVec += FVector2D(Dx, -Dy) * WheelMouseSpeed;   // screen space: y down
		// a gamepad's right stick points straight at a slice
		const FVector2D Stick(PC->GetInputAnalogKeyState(EKeys::Gamepad_RightX), PC->GetInputAnalogKeyState(EKeys::Gamepad_RightY));
		if (Stick.Size() > 0.4f) WheelVec = FVector2D(Stick.X, -Stick.Y).GetSafeNormal() * WheelRadius;
		// held at the rim, so moving the mouse sideways swings the pointer round the wheel
		if (WheelVec.Size() > WheelRadius) WheelVec = WheelVec.GetSafeNormal() * WheelRadius;
		UpdateWheelPick();
	}
	// the weapon's reticle gives way to the grab's while something is held
	IKfHoldAbility* H = Hold();
	if (Current) Current->bSuppressReticle = (H && H->IsHoldingSomething()) || bWheelOpen;   // and the wheel covers it
}
