// Kerf Slicer - drop this on any actor with static meshes to make them cuttable when play begins.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "KfSliceableComponent.generated.h"

class AKfDebris;
class UMaterialInterface;

UCLASS(ClassGroup = (KerfSlicer), meta = (BlueprintSpawnableComponent, DisplayName = "Kf Sliceable"))
class KERFSLICER_API UKfSliceableComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	/** Shown where it is cut open. Null: its own material. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sliceable") TObjectPtr<UMaterialInterface> InteriorMaterial;
	/** Falls and tumbles from the start. Off: stays put until it is cut (the pieces fall). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sliceable") bool bSimulatePhysics = false;
	/** Only static mesh components with this tag (None: all of them). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sliceable") FName OnlyComponentsTagged;

	/** The pieces made at BeginPlay (they are separate actors from then on). */
	UPROPERTY(BlueprintReadOnly, Category = "Sliceable") TArray<TObjectPtr<AKfDebris>> Pieces;

	/** Convert now (BeginPlay does this). */
	UFUNCTION(BlueprintCallable, Category = "Sliceable") void Convert();

	virtual void BeginPlay() override;
};
