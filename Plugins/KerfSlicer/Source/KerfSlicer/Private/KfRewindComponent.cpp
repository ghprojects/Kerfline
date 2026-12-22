// Kerf Slicer - the rewind.
#include "KfRewindComponent.h"
#include "KfDebris.h"
#include "KfGrabComponent.h"
#include "KfUISound.h"
#include "KfView.h"
#include "KfSlicerSettings.h"
#include "Components/PointLightComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"

UKfRewindComponent::UKfRewindComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
}

void UKfRewindComponent::BeginPlay()
{
	Super::BeginPlay();
	if (UKfSliceSubsystem* S = UKfSliceSubsystem::Get(this)) S->OnRewound.AddDynamic(this, &UKfRewindComponent::HandleRewound);
	if (AActor* Owner = GetOwner(); Owner && Owner->GetRootComponent())
	{
		Light = NewObject<UPointLightComponent>(Owner, TEXT("RewindLight"));
		Light->SetupAttachment(Owner->GetRootComponent());
		Light->SetUsingAbsoluteLocation(true);
		Light->SetIntensityUnits(ELightUnits::Lumens);
		Light->SetIntensity(0.f);
		Light->SetAttenuationRadius(450.f);
		Light->SetCastShadows(false);
		Light->SetVisibility(false);
		Light->RegisterComponent();
	}
}

void UKfRewindComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UKfSliceSubsystem* S = UKfSliceSubsystem::Get(this)) S->OnRewound.RemoveDynamic(this, &UKfRewindComponent::HandleRewound);
	Super::EndPlay(Reason);
}

void UKfRewindComponent::BeginRewind()
{
	if (bHeld) return;
	bHeld = true;
	Family = FKfRewindFamily();
	State = EKfRewindState::NoTarget;
}

void UKfRewindComponent::EndRewind()
{
	bHeld = false;
	Family = FKfRewindFamily();
	State = EKfRewindState::Idle;
}

int32 UKfRewindComponent::GetCutsLeft() const
{
	const UKfSliceSubsystem* S = UKfSliceSubsystem::Get(this);
	return S ? S->RewindCutsLeft(Family) : 0;
}

FVector UKfRewindComponent::GetFocus() const
{
	const UKfSliceSubsystem* S = UKfSliceSubsystem::Get(this);
	return S ? S->GetRewindFocus() : FVector::ZeroVector;
}

void UKfRewindComponent::HandleRewound(AActor* Restored)
{
	if (!bMine) return;   // someone else's rewind
	if (FuseSoundT <= 0.f) { KfUISound::Play(this, EKfUISound::Fuse, SoundVolume); FuseSoundT = 0.08f; }
	OnRestored.Broadcast(Restored);
}

void UKfRewindComponent::TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(Dt, TickType, ThisTickFunction);
	FuseSoundT -= Dt;
	UKfSliceSubsystem* S = UKfSliceSubsystem::Get(this);
	if (!S) return;
	if (bHandleInput && Key.IsValid())
	{
		const APawn* Pawn = Cast<APawn>(GetOwner());
		const APlayerController* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
		if (PC)
		{
			const bool bDown = PC->IsInputKeyDown(Key);
			if (bDown && !bHeld) BeginRewind();
			else if (!bDown && bHeld) EndRewind();
		}
	}
	if (!S->IsRewinding()) bMine = false;
	if (bHeld && !S->IsRewinding())
	{
		if (!Family.IsSet() || S->RewindCutsLeft(Family) == 0)
		{
			if (State == EKfRewindState::Rewinding) State = EKfRewindState::Done;   // whole again: stays done until let go
			else if (State != EKfRewindState::Done)
			{
				const KfView::FView V = KfView::Get(GetOwner());
				Family = S->RewindFamilyNear(V.Location, V.Forward(), Range, AimRadius, GetOwner());
				State = Family.IsSet() ? EKfRewindState::Rewinding : EKfRewindState::NoTarget;
			}
		}
		if (State == EKfRewindState::Rewinding && Family.IsSet() && S->RewindCutsLeft(Family) > 0)
		{
			if (!S->RewindStep(Family))
			{
				// refused (a piece is being cut, or a character cannot be made whole now): give up after a moment
				StuckT += Dt;
				if (StuckT > 0.75f) State = EKfRewindState::Done;
			}
			else
			{
				StuckT = 0.f;
				bMine = true;
				KfUISound::Play(this, EKfUISound::Rewind, SoundVolume);
				// a held piece that is flying back is let go
				if (UKfGrabComponent* G = GetOwner()->FindComponentByClass<UKfGrabComponent>())
					if (const AKfDebris* H = Cast<AKfDebris>(G->GetHeld()); H && H->bRewinding) G->Drop();
			}
		}
	}
	if (Light)
	{
		const bool bOn = S->IsRewinding() && LightLumens > 0.f;
		Light->SetVisibility(bOn);
		if (bOn)
		{
			Light->SetWorldLocation(S->GetRewindFocus());
			Light->SetLightColor(UKfSlicerSettings::Get().RewindGlow);
			Light->SetIntensity(LightLumens);
		}
	}
}
