// Kerfline - the subway: a stretch of double-track tunnel built from the Modular Subway Tunnels pack
// (/Game/ModularSubwayTunnels, optional). Like the relay station, one actor holds it all and builds it
// in its construction script, so it shows in the editor as well as in the game. The map /Game/Maps/Subway
// holds one; without the pack the game mode falls back to the relay station.
//
// Layout (world, actor at the origin): the tunnel runs along X, 99 m of play area (x = -4950 .. 4950)
// between two hermetic gate walls. Two track bays, y < 0 and y > 0, are joined by a row of arches down
// the middle. Each gate wall has one closed gate and one open doorway; behind the open one a dark stretch
// of tunnel runs on to a dead end - that is where the monsters come from. The walking floor is z = 0.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "KfSubway.generated.h"

class UInstancedStaticMeshComponent;
class UPointLightComponent;
class UExponentialHeightFogComponent;
class UPostProcessComponent;
class UMaterialInstanceDynamic;

UCLASS()
class KERFLINE_API AKfSubway : public AActor
{
	GENERATED_BODY()
public:
	AKfSubway();

	static constexpr int32 Segments = 9;           // play area, in tunnel sections
	static constexpr double SegLen = 1100;          // one section of the pack's tunnel box
	static constexpr double HalfLen = Segments * SegLen / 2;
	static constexpr double HalfWidth = 785.5;      // inner walls at y = +-HalfWidth
	static constexpr double BayY = 413.5;           // the two bays' centre lines
	static constexpr double Height = 619;           // ceiling over the floor
	static constexpr double Drop = 37;              // the tunnel box sits this far below the walking floor

	// Is the pack in the project?
	static bool IsAvailable();

	virtual void OnConstruction(const FTransform& Xf) override;
	virtual void BeginPlay() override;

	int32 NumPieces() const { return PieceCount; }
	void GetFlickers(TArray<TPair<UPointLightComponent*, float>>& Out) const;
	// Where monsters appear (behind the open doors) and the point each walks to first (just inside).
	void GetSpawnPoints(TArray<FVector>& Out, TArray<FVector>& OutEntry) const;
	FTransform StartTransform() const;              // the player start the map uses

	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UInstancedStaticMeshComponent>> Parts;   // one per pack mesh
	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> Hull;     // invisible collision: floor, walls, ceiling, arch piers
	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> Backing;  // concrete behind the gates and at the dead ends
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UPointLightComponent>> Lights;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UExponentialHeightFogComponent> Fog;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPostProcessComponent> Exposure;

private:
	void Build();
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> BackingMat;
	int32 PieceCount = 0;
};
