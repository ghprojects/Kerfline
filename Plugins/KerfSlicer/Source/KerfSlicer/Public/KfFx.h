// Kerf Slicer - the cutter's beam: a flat fan of light that fades out in a moment.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "KfFx.generated.h"

class UProceduralMeshComponent;
class UPointLightComponent;
class UMaterialInterface;

USTRUCT(BlueprintType)
struct KERFSLICER_API FKfBeamStyle
{
	GENERATED_BODY()
	/** Colour of the fan and its flash (the default material glows in this colour). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Beam") FLinearColor Color = FLinearColor(0.15f, 1.f, 0.85f);
	/** Glow strength of the default material. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Beam", meta = (ClampMin = "0")) float Intensity = 6.f;
	/** Optional material for the fan (two-sided, translucent or emissive). Null: an emissive colour. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Beam") TObjectPtr<UMaterialInterface> Material;
	/** Seconds until it has faded. 0: no beam is drawn. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Beam", meta = (ClampMin = "0")) float Lifetime = 0.12f;
	/** Width of the fan where it leaves the muzzle, cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Beam", meta = (ClampMin = "0")) float MuzzleWidth = 9.2f;
	/** Light flash at the far end. 0: none. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Beam", meta = (ClampMin = "0")) float FlashLumens = 9000.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Beam", meta = (ClampMin = "0")) float FlashRadius = 600.f;
};

UCLASS(NotPlaceable)
class KERFSLICER_API AKfBeamFx : public AActor
{
	GENERATED_BODY()
public:
	AKfBeamFx();
	// a flat fan from the muzzle edge (P0, P1) to the far ends (P2 beside P1, P3 beside P0), world space
	static AKfBeamFx* SpawnQuad(UWorld* World, const FVector& P0, const FVector& P1, const FVector& P2, const FVector& P3, const FKfBeamStyle& Style);
	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY(VisibleAnywhere, Category = "Beam") TObjectPtr<UProceduralMeshComponent> Fan;
	UPROPERTY(VisibleAnywhere, Category = "Beam") TObjectPtr<UPointLightComponent> Flash;

private:
	float Life = 0.12f;
	float Total = 0.12f;
	float Lumens = 9000.f;
};
