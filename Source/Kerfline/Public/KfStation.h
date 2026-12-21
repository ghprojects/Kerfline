// Kerfline - Relay Station K-7, maintenance hall: an original derelict interior built from code.
// One actor holds the whole hall (walls, floor, pillars, lights, fog, exposure), and builds it in its
// construction script, so the hall shows in the editor as well as in the game. The map
// /Game/Maps/RelayStation holds one; if a level has none, the game mode spawns one.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "KfStation.generated.h"

class UInstancedStaticMeshComponent;
class UPointLightComponent;
class UExponentialHeightFogComponent;
class UPostProcessComponent;
class UMaterialInstanceDynamic;

UCLASS()
class KERFLINE_API AKfStation : public AActor
{
	GENERATED_BODY()
public:
	AKfStation();

	static constexpr double HX = 3200;   // half length
	static constexpr double HY = 2000;   // half width
	static constexpr double HZ = 900;    // height
	static constexpr double DeckZ = 265; // top of the catwalk along the +Y wall
	static constexpr double DeckY = 1600; // its inner edge

	virtual void OnConstruction(const FTransform& Xf) override;
	virtual void BeginPlay() override;

	int32 NumBlocks() const { return BlockCount; }
	// lights that flicker (the game mode animates them), with their steady brightness
	void GetFlickers(TArray<TPair<UPointLightComponent*, float>>& Out) const;

	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UInstancedStaticMeshComponent>> Blocks;  // one per material
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UPointLightComponent>> Lights;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UExponentialHeightFogComponent> Fog;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPostProcessComponent> Exposure;

private:
	void Build();
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> Mids;
	int32 BlockCount = 0;
};
