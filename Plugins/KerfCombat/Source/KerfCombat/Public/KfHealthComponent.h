// Kerf Combat - health for anything that can be hurt: add it to a character (or any actor).
//
// It keeps the health, takes damage (from your code, or the engine's Apply Damage when Apply Actor Damage
// is on), heals, regenerates after a quiet spell, dies once, and can be revived. Optional parts (limbs,
// a head...) can be lost one by one, each costing health or killing outright: count them to make a
// character limp or crawl. Everything it does is announced by events.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "KfHealthComponent.generated.h"

class UKfHealthComponent;
class UDamageType;
class AController;

/** A part that can be lost (cut off, shot off, broken). */
USTRUCT(BlueprintType)
struct KERFCOMBAT_API FKfHealthPart
{
	GENERATED_BODY()
	/** Its name, e.g. arm_l. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part") FName Name;
	/** What it is, to count by, e.g. Arm or Leg. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part") FName Group;
	/** Health taken from the whole body when it is lost. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part", meta = (ClampMin = "0")) float DamageOnLoss = 0.f;
	/** Losing it kills (a head, say). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part") bool bFatal = false;
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Part") bool bLost = false;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FKfOnHealthChanged, UKfHealthComponent*, Health, float, NewHealth, float, Delta);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FKfOnDamaged, UKfHealthComponent*, Health, float, Damage, AActor*, Causer);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FKfOnDeath, UKfHealthComponent*, Health, AActor*, Causer);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FKfOnPartLost, UKfHealthComponent*, Health, FName, Part, FName, Group);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FKfOnRevived, UKfHealthComponent*, Health);

UCLASS(ClassGroup = (KerfCombat), meta = (BlueprintSpawnableComponent, DisplayName = "Kf Health"))
class KERFCOMBAT_API UKfHealthComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UKfHealthComponent();

	// ---- health
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Health", meta = (ClampMin = "1")) float MaxHealth = 100.f;
	/** Health at the start; below 0: Max Health. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Health") float StartHealth = -1.f;
	/** Takes no damage (healing still works). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Health") bool bInvulnerable = false;
	/** Multiplies all damage taken (difficulty, armour). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Health", meta = (ClampMin = "0")) float DamageScale = 1.f;
	/** Take the damage the engine sends the owner (Apply Damage, Apply Point Damage...). Turn off when the owner's own Take Damage calls Apply Damage here. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Health") bool bApplyActorDamage = true;

	// ---- regeneration
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Regeneration") bool bRegenerate = false;
	/** Seconds without damage before it starts. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Regeneration", meta = (EditCondition = "bRegenerate", ClampMin = "0")) float RegenDelay = 4.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Regeneration", meta = (EditCondition = "bRegenerate", ClampMin = "0")) float RegenPerSecond = 3.f;
	/** Regenerates up to this fraction of Max Health (e.g. 0.5: only back to half). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Regeneration", meta = (EditCondition = "bRegenerate", ClampMin = "0", ClampMax = "1")) float RegenLimit = 1.f;

	// ---- parts
	/** Parts that can be lost (limbs, a head...). Optional. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Parts") TArray<FKfHealthPart> Parts;

	// ---- events
	UPROPERTY(BlueprintAssignable, Category = "Health") FKfOnHealthChanged OnHealthChanged;
	UPROPERTY(BlueprintAssignable, Category = "Health") FKfOnDamaged OnDamaged;
	UPROPERTY(BlueprintAssignable, Category = "Health") FKfOnDeath OnDeath;
	UPROPERTY(BlueprintAssignable, Category = "Health") FKfOnPartLost OnPartLost;
	UPROPERTY(BlueprintAssignable, Category = "Health") FKfOnRevived OnRevived;

	// ---- actions
	/** Take damage (scaled by Damage Scale). Returns what was taken. Nothing when dead or invulnerable. */
	UFUNCTION(BlueprintCallable, Category = "Health") float ApplyDamage(float Damage, AActor* Causer = nullptr);
	/** Heal (not past Max Health, not while dead). Returns what was healed. */
	UFUNCTION(BlueprintCallable, Category = "Health") float Heal(float Amount);
	/** Set the health outright (clamped). Reaching 0 kills. */
	UFUNCTION(BlueprintCallable, Category = "Health") void SetHealth(float NewHealth);
	/** Die now, whatever the health. */
	UFUNCTION(BlueprintCallable, Category = "Health") void Kill(AActor* Causer = nullptr);
	/** Come back to life with this fraction of Max Health; every part is restored. */
	UFUNCTION(BlueprintCallable, Category = "Health") void Revive(float HealthFraction = 1.f);
	/** Lose a part: costs its Damage On Loss, kills if it is fatal. False if there is no such part or it was already lost. */
	UFUNCTION(BlueprintCallable, Category = "Health|Parts") bool LosePart(FName Part, AActor* Causer = nullptr);
	/** Add a part (or reset one of that name). */
	UFUNCTION(BlueprintCallable, Category = "Health|Parts") void AddPart(FName Part, FName Group, float DamageOnLoss = 0.f, bool bFatal = false);

	// ---- state
	UFUNCTION(BlueprintPure, Category = "Health") float GetHealth() const { return Health; }
	UFUNCTION(BlueprintPure, Category = "Health") float GetMaxHealth() const { return MaxHealth; }
	UFUNCTION(BlueprintPure, Category = "Health") float GetHealthFraction() const { return MaxHealth > 0 ? Health / MaxHealth : 0.f; }
	UFUNCTION(BlueprintPure, Category = "Health") bool IsDead() const { return bDead; }
	UFUNCTION(BlueprintPure, Category = "Health") bool IsAlive() const { return !bDead; }
	UFUNCTION(BlueprintPure, Category = "Health") bool IsFullHealth() const { return Health >= MaxHealth; }
	/** Seconds since damage was last taken (large if never). */
	UFUNCTION(BlueprintPure, Category = "Health") float GetTimeSinceDamage() const { return SinceDamage; }
	UFUNCTION(BlueprintPure, Category = "Health|Parts") bool IsPartLost(FName Part) const;
	/** How many parts are lost: all of them, or just one Group (e.g. Leg). */
	UFUNCTION(BlueprintPure, Category = "Health|Parts") int32 CountLostParts(FName Group = NAME_None) const;
	/** How many parts are left: all of them, or just one Group. */
	UFUNCTION(BlueprintPure, Category = "Health|Parts") int32 CountParts(FName Group = NAME_None, bool bOnlyRemaining = true) const;

	/** Advance regeneration by Dt seconds (the component's tick does this; call it yourself to drive it by hand). */
	void Regenerate(float Dt);

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& E) override;
#endif

private:
	UFUNCTION() void HandleAnyDamage(AActor* DamagedActor, float Damage, const UDamageType* DamageType, AController* InstigatedBy, AActor* DamageCauser);
	void Changed(float Old);
	void Die(AActor* Causer);
	void Reset();

	UPROPERTY(VisibleInstanceOnly, Category = "Health") float Health = 100.f;
	bool bDead = false;
	bool bStarted = false;
	float SinceDamage = 1e6f;
};
