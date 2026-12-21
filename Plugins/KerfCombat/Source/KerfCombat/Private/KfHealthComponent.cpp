// Kerf Combat - health.
#include "KfHealthComponent.h"
#include "GameFramework/Actor.h"

UKfHealthComponent::UKfHealthComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	Reset();
}

void UKfHealthComponent::Reset()
{
	Health = StartHealth < 0.f ? MaxHealth : FMath::Clamp(StartHealth, 0.f, MaxHealth);
	bDead = false;
	SinceDamage = 1e6f;
}

void UKfHealthComponent::BeginPlay()
{
	Super::BeginPlay();
	if (!bStarted) { Reset(); bStarted = true; }
	if (bApplyActorDamage && GetOwner()) GetOwner()->OnTakeAnyDamage.AddUniqueDynamic(this, &UKfHealthComponent::HandleAnyDamage);
	if (Health <= 0.f) Die(nullptr);
}

#if WITH_EDITOR
void UKfHealthComponent::PostEditChangeProperty(FPropertyChangedEvent& E)
{
	Super::PostEditChangeProperty(E);
	if (!bStarted) Reset();
}
#endif

void UKfHealthComponent::HandleAnyDamage(AActor*, float Damage, const UDamageType*, AController*, AActor* DamageCauser)
{
	ApplyDamage(Damage, DamageCauser);
}

void UKfHealthComponent::Changed(float Old)
{
	if (Health != Old) OnHealthChanged.Broadcast(this, Health, Health - Old);
}

float UKfHealthComponent::ApplyDamage(float Damage, AActor* Causer)
{
	bStarted = true;
	if (bDead || bInvulnerable || Damage <= 0.f) return 0.f;
	const float Old = Health;
	Health = FMath::Max(0.f, Health - Damage * DamageScale);
	SinceDamage = 0.f;
	const float Taken = Old - Health;
	Changed(Old);
	if (Taken > 0.f) OnDamaged.Broadcast(this, Taken, Causer);
	if (Health <= 0.f) Die(Causer);
	return Taken;
}

float UKfHealthComponent::Heal(float Amount)
{
	bStarted = true;
	if (bDead || Amount <= 0.f) return 0.f;
	const float Old = Health;
	Health = FMath::Min(MaxHealth, Health + Amount);
	Changed(Old);
	return Health - Old;
}

void UKfHealthComponent::SetHealth(float NewHealth)
{
	bStarted = true;
	if (bDead) return;
	const float Old = Health;
	Health = FMath::Clamp(NewHealth, 0.f, MaxHealth);
	Changed(Old);
	if (Health <= 0.f) Die(nullptr);
}

void UKfHealthComponent::Kill(AActor* Causer)
{
	bStarted = true;
	if (bDead) return;
	const float Old = Health;
	Health = 0.f;
	Changed(Old);
	Die(Causer);
}

void UKfHealthComponent::Die(AActor* Causer)
{
	if (bDead) return;
	bDead = true;
	OnDeath.Broadcast(this, Causer);
}

void UKfHealthComponent::Revive(float HealthFraction)
{
	bStarted = true;
	const bool bWasDead = bDead;
	const float Old = Health;
	bDead = false;
	for (FKfHealthPart& P : Parts) P.bLost = false;
	Health = FMath::Clamp(HealthFraction, 0.01f, 1.f) * MaxHealth;
	SinceDamage = 1e6f;
	Changed(Old);
	if (bWasDead) OnRevived.Broadcast(this);
}

bool UKfHealthComponent::LosePart(FName Part, AActor* Causer)
{
	bStarted = true;
	FKfHealthPart* P = Parts.FindByPredicate([Part](const FKfHealthPart& X) { return X.Name == Part; });
	if (!P || P->bLost) return false;
	P->bLost = true;
	const float Damage = P->DamageOnLoss;
	const bool bFatal = P->bFatal;
	const FName Group = P->Group;
	OnPartLost.Broadcast(this, Part, Group);
	if (Damage > 0.f && !bInvulnerable) ApplyDamage(Damage, Causer);
	if (bFatal) Kill(Causer);
	return true;
}

void UKfHealthComponent::AddPart(FName Part, FName Group, float DamageOnLoss, bool bFatal)
{
	FKfHealthPart* P = Parts.FindByPredicate([Part](const FKfHealthPart& X) { return X.Name == Part; });
	if (!P) { P = &Parts.AddDefaulted_GetRef(); P->Name = Part; }
	P->Group = Group;
	P->DamageOnLoss = DamageOnLoss;
	P->bFatal = bFatal;
	P->bLost = false;
}

bool UKfHealthComponent::IsPartLost(FName Part) const
{
	const FKfHealthPart* P = Parts.FindByPredicate([Part](const FKfHealthPart& X) { return X.Name == Part; });
	return P && P->bLost;
}

int32 UKfHealthComponent::CountLostParts(FName Group) const
{
	int32 N = 0;
	for (const FKfHealthPart& P : Parts) if (P.bLost && (Group.IsNone() || P.Group == Group)) ++N;
	return N;
}

int32 UKfHealthComponent::CountParts(FName Group, bool bOnlyRemaining) const
{
	int32 N = 0;
	for (const FKfHealthPart& P : Parts) if ((!bOnlyRemaining || !P.bLost) && (Group.IsNone() || P.Group == Group)) ++N;
	return N;
}

void UKfHealthComponent::Regenerate(float Dt)
{
	SinceDamage += Dt;
	if (!bRegenerate || bDead || SinceDamage < RegenDelay || RegenPerSecond <= 0.f) return;
	const float Cap = MaxHealth * RegenLimit;
	if (Health >= Cap) return;
	const float Old = Health;
	Health = FMath::Min(Cap, Health + RegenPerSecond * Dt);
	Changed(Old);
}

void UKfHealthComponent::TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(Dt, TickType, ThisTickFunction);
	Regenerate(Dt);
}
